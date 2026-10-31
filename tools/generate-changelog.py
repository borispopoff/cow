#!/usr/bin/env python3
"""Build release notes from local Git history and Forgejo PR metadata."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from datetime import date, datetime
import importlib.util
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen


# Full PR records are expensive for Forgejo to assemble. Keep each request
# small enough to finish on the hosted runners during busy periods.
PAGE_SIZE = 10
REQUEST_TIMEOUT = 30


CATEGORIES = (
    ("Added", {"type/new-feature", "type/feature-request"}),
    ("Fixed", {"type/bug"}),
    ("Changed", {"type/augmentation"}),
    ("Removed", {"config/remove-cmd"}),
    ("Documentation", {"relates/docs"}),
    ("Internal improvements", {"type/internal-improvement"}),
    ("Other changes", set()),
)


def git(*args):
    return subprocess.check_output(["git", *args], text=True).strip()


def release_commits(version, ref="HEAD"):
    if git("rev-parse", "--is-shallow-repository") == "true":
        raise ValueError("Changelog generation needs a full Git checkout")
    tags = git("tag", "--merged", ref, "--sort=-version:refname").splitlines()
    def version_key(value):
        return tuple(map(int, value.split("."))) + (0,) * (2 - value.count("."))

    target = version_key(version)
    stable = [tag for tag in tags if re.fullmatch(r"\d+\.\d+(?:\.\d+)?", tag)
              and version_key(tag) < target]
    base = stable[0] if stable else None
    span = f"{base}..{ref}" if base else ref
    return set(git("rev-list", span).splitlines())


class Forgejo:
    def __init__(self, url, repository, token=""):
        self.endpoint = f"{url}/api/v1/repos/{repository}/pulls"
        self.token = token

    def page(self, number):
        # Creation order stays stable when old PRs receive comments or labels.
        query = urlencode(dict(state="all", sort="oldest", limit=PAGE_SIZE, page=number))
        headers = {"Accept": "application/json"}
        if self.token:
            headers["Authorization"] = "token " + self.token
        request = Request(self.endpoint + "?" + query, headers=headers)
        for attempt in range(3):
            try:
                with urlopen(request, timeout=REQUEST_TIMEOUT) as response:
                    data = json.load(response)
                    if not isinstance(data, list) or any(
                        not isinstance(pr, dict) or not pr.get("number")
                        for pr in data
                    ):
                        raise ValueError(f"Invalid PR list on page {number}")
                    return data, response.headers
            except HTTPError as error:
                if error.code not in (408, 429, 500, 502, 503, 504):
                    raise
                reason = f"HTTP {error.code}"
                retry_after = error.headers.get("Retry-After", "0")
                delay = max(2 ** attempt, int(retry_after)
                            if retry_after.isdecimal() else 0)
                if attempt == 2 or delay > 30:
                    raise
            except (URLError, TimeoutError, ConnectionError) as error:
                if attempt == 2:
                    raise
                reason = str(error)
                delay = 2 ** attempt
            print(f"changelog: PR page {number}: {reason}; retrying in {delay}s",
                  file=sys.stderr)
            time.sleep(delay)

    def pulls(self):
        first, headers = self.page(1)
        total = headers.get("X-Total-Count")
        if total is None:
            raise ValueError("Forgejo did not supply X-Total-Count")
        total = int(total)
        if total and not first:
            raise ValueError("Forgejo returned an empty first PR page")
        # Use the actual page size in case the server caps the requested limit.
        pages = math.ceil(total / len(first)) if first else 1
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(self.page, range(2, pages + 1)))
        pulls = {pr["number"]: pr for pr in first}
        for rows, _ in results:
            pulls.update((pr["number"], pr) for pr in rows)
        if len(pulls) != total:
            raise ValueError("PR pagination changed during generation; rerun the job")
        print(f"changelog: {len(pulls)} PRs in {pages} API requests", file=sys.stderr)
        return list(pulls.values())


def category(pr):
    labels = {label["name"] for label in pr.get("labels", [])}
    if "skip/changelog" in labels:
        return None
    return next(name for name, matches in CATEGORIES
                if labels & matches or not matches)


def render(version, url, repository, commits, pulls):
    merged = [pr for pr in pulls if pr.get("merged")]
    selected = [pr for pr in merged if pr.get("merge_commit_sha") in commits]
    # Match the old generator's newest-updated order within each category.
    selected.sort(key=lambda pr: datetime.fromisoformat(
        pr["updated_at"].replace("Z", "+00:00")), reverse=True)
    first = {}
    for pr in sorted(merged, key=lambda pr: pr["number"]):
        login = pr["user"]["login"]
        first.setdefault(login.casefold(), pr)
    numbers = {pr["number"] for pr in selected}
    newcomers = sorted((pr for pr in first.values() if pr["number"] in numbers),
                       key=lambda pr: pr["user"]["login"].casefold())
    lines = [f"## [{version}]({url}/{repository}/releases/tag/{version}) - {date.today()}", ""]
    if newcomers:
        lines += ["### New contributors", ""]
        for pr in newcomers:
            login, number = pr["user"]["login"], pr["number"]
            lines.append(f"- [@{login}]({url}/{login}) contributed for the first time "
                         f"in [PR #{number}]({url}/{repository}/pulls/{number}).")
        lines.append("")
    groups = {name: [] for name, _ in CATEGORIES}
    for pr in selected:
        name = category(pr)
        if name is None:
            continue
        login, number = pr["user"]["login"], pr["number"]
        draft = Path("release-notes") / f"{number}.md"
        description = draft.read_text().strip() if draft.is_file() else pr["title"]
        for line in description.splitlines():
            groups[name].append(f"- [PR]({url}/{repository}/pulls/{number}): {line} "
                                f"— [@{login}]({url}/{login})")
    for name, entries in groups.items():
        if entries:
            lines += [f"### {name}", "", *entries, ""]
    return "\n".join(lines).rstrip() + "\n"


def write_atomic(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(mode="w", dir=path.parent, delete=False) as stream:
        temporary = Path(stream.name)
        try:
            stream.write(content)
            stream.close()
            temporary.chmod(path.stat().st_mode & 0o777 if path.exists() else 0o644)
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    parser.add_argument("release_notes", type=Path)
    parser.add_argument("changelog", nargs="?", default=Path("CHANGELOG.md"), type=Path)
    parser.add_argument("--preview", action="store_true",
                        help="write release notes without rewriting the changelog")
    args = parser.parse_args()
    if not re.fullmatch(r"\d+\.\d+(?:\.\d+)?", args.version):
        raise ValueError("Invalid release version")
    changelog = args.changelog.read_text() if not args.preview else ""
    if re.search(r"^## \[" + re.escape(args.version) + r"\]", changelog, re.M):
        raise ValueError(f"CHANGELOG already contains release {args.version}")
    started = time.monotonic()
    commits = release_commits(args.version)
    url = os.environ.get("FORGEJO_SERVER_URL", "https://codeberg.org").rstrip("/")
    repository = os.environ.get("FORGEJO_REPOSITORY", "cow-wm/cow")
    api = Forgejo(url, repository, os.environ.get("GITEA_TOKEN", ""))
    pulls = api.pulls() if commits else []
    release = render(args.version, url, repository, commits, pulls)
    spec = importlib.util.spec_from_file_location(
        "format_markdown", Path(__file__).with_name("format-markdown.py"))
    formatter = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(formatter)
    release = formatter.format_markdown(release)
    updated = formatter.format_markdown("# Changelog\n\n" + release + "\n" +
                                         changelog.partition("\n")[2].lstrip("\n"))
    write_atomic(args.release_notes, release)
    if not args.preview:
        write_atomic(args.changelog, updated)
    print(f"changelog: generated in {time.monotonic() - started:.2f}s", file=sys.stderr)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"changelog: {error}")
