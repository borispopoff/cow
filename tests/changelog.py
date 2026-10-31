#!/usr/bin/env python3
"""Offline checks for release selection, rendering and API failures."""

from contextlib import contextmanager
from io import BytesIO
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.parse import parse_qs, urlsplit

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("changelog", ROOT / "tools/generate-changelog.py")
changelog = importlib.util.module_from_spec(spec)
spec.loader.exec_module(changelog)


def pr(number, author="old", sha="current", labels=(), **extra):
    return dict(number=number, user={"login": author}, merge_commit_sha=sha,
                merged=True, labels=[{"name": name} for name in labels],
                title=f"Change {number}", updated_at="2026-10-01T00:00:00Z", **extra)


@contextmanager
def directory():
    previous = Path.cwd()
    with tempfile.TemporaryDirectory() as name:
        os.chdir(name)
        try:
            yield Path(name)
        finally:
            os.chdir(previous)


class ChangelogTests(unittest.TestCase):
    def render(self, pulls):
        return changelog.render("0.5", "https://example.org", "owner/repo",
                                {"current"}, pulls)

    def test_selection_categories_and_contributors(self):
        pulls = [pr(1, sha="old"), pr(2, labels=["type/bug"]),
                 pr(3, "new", labels=["type/new-feature", "type/bug"]),
                 pr(4, "hidden", labels=["skip/changelog"]),
                 pr(5, sha="other-branch")]
        output = self.render(pulls)
        self.assertIn("### Added", output)
        self.assertIn("### Fixed", output)
        self.assertNotIn("Change 1", output)
        self.assertNotIn("Change 4", output)
        self.assertNotIn("Change 5", output)
        self.assertIn("[@new](https://example.org/new) contributed", output)
        self.assertIn("[@hidden](https://example.org/hidden) contributed", output)
        self.assertNotIn("[@old](https://example.org/old) contributed", output)
        self.assertIn("— [@old](https://example.org/old)", output)

    def test_open_and_unmerged_pulls_are_excluded(self):
        pull = pr(1)
        pull["merged"] = False
        self.assertNotIn("Change", self.render([pull]))

    def test_first_contributor_uses_creation_order(self):
        output = self.render([pr(2, "new"), pr(1, "NEW", sha="other-branch")])
        self.assertNotIn("New contributors", output)

    def test_draft_and_category_order(self):
        with directory():
            Path("release-notes").mkdir()
            Path("release-notes/2.md").write_text("Custom release note\nSecond line\n")
            output = self.render([pr(2, labels=["type/bug"]),
                                  pr(3, labels=["type/new-feature"])])
        self.assertIn("Custom release note", output)
        self.assertIn("Second line", output)
        self.assertLess(output.index("### Added"), output.index("### Fixed"))

    def test_pagination_uses_server_page_size_and_reuses_metadata(self):
        api = changelog.Forgejo("https://example.org", "owner/repo")
        rows = [pr(n) for n in range(1, 8)]
        def page(number):
            return rows[(number-1)*2:number*2], {"X-Total-Count": "7"}
        with patch.object(api, "page", side_effect=page) as request:
            self.assertEqual(len(api.pulls()), 7)
            self.assertEqual(sorted(call.args[0] for call in request.call_args_list),
                             [1, 2, 3, 4])

    def test_missing_page_fails(self):
        api = changelog.Forgejo("https://example.org", "owner/repo")
        with patch.object(api, "page", return_value=([pr(1)], {"X-Total-Count": "2"})):
            with self.assertRaises(ValueError):
                api.pulls()

    def test_request_retries_and_authentication(self):
        api = changelog.Forgejo("https://example.org", "owner/repo", "test-token")
        response = BytesIO(json.dumps([pr(1)]).encode())
        response.headers = {"X-Total-Count": "1"}
        transient = HTTPError(api.endpoint, 503, "Unavailable", {}, None)
        with patch.object(changelog, "urlopen", side_effect=[transient, response]) as get, \
             patch.object(changelog.time, "sleep") as sleep:
            rows, _ = api.page(2)
            self.assertEqual(rows[0]["number"], 1)
            self.assertEqual(get.call_count, 2)
            request = get.call_args.args[0]
            self.assertEqual(request.get_header("Authorization"), "token test-token")
            self.assertEqual(parse_qs(urlsplit(request.full_url).query)["page"], ["2"])
            self.assertEqual(parse_qs(urlsplit(request.full_url).query)["limit"], ["10"])
            self.assertEqual(get.call_args.kwargs["timeout"], 30)
            sleep.assert_called_once_with(1)
        for status, attempts in [(401, 1), (503, 3)]:
            with patch.object(changelog, "urlopen", side_effect=HTTPError(
                api.endpoint, status, "Failed", {}, None)) as get, \
                 patch.object(changelog.time, "sleep"):
                with self.assertRaises(HTTPError):
                    api.page(1)
                self.assertEqual(get.call_count, attempts)

    def test_read_timeout_retries_only_the_failed_page(self):
        api = changelog.Forgejo("https://example.org", "owner/repo")
        response = BytesIO(json.dumps([pr(11)]).encode())
        response.headers = {"X-Total-Count": "11"}
        with patch.object(changelog, "urlopen", side_effect=[
            TimeoutError("The read operation timed out"), response]) as get, \
             patch.object(changelog.time, "sleep"):
            rows, _ = api.page(2)
            self.assertEqual(rows[0]["number"], 11)
            self.assertEqual(get.call_count, 2)
            for call in get.call_args_list:
                self.assertEqual(parse_qs(urlsplit(call.args[0].full_url).query),
                                 {"state": ["all"], "sort": ["oldest"],
                                  "limit": ["10"], "page": ["2"]})

    def test_failed_generation_leaves_outputs_unchanged(self):
        with directory() as root:
            notes, history = root / "notes", root / "CHANGELOG.md"
            notes.write_text("Existing notes\n")
            history.write_text("# Changelog\n\nOld release.\n")
            args = ["generate", "0.5", str(notes), str(history)]
            with patch.object(sys, "argv", args), \
                 patch.object(changelog, "release_commits", return_value={"current"}), \
                 patch.object(changelog.Forgejo, "pulls", side_effect=ValueError("failed")):
                with self.assertRaises(ValueError):
                    changelog.main()
            self.assertEqual(notes.read_text(), "Existing notes\n")
            self.assertEqual(history.read_text(), "# Changelog\n\nOld release.\n")

    def test_preview_does_not_need_changelog_and_empty_range_avoids_api(self):
        with directory() as root:
            notes = root / "notes"
            with patch.object(sys, "argv", ["generate", "0.5", str(notes), "--preview"]), \
                 patch.object(changelog, "release_commits", return_value=set()), \
                 patch.object(changelog.Forgejo, "pulls") as get:
                changelog.main()
                get.assert_not_called()
            self.assertIn("## [0.5]", notes.read_text())
            self.assertFalse((root / "CHANGELOG.md").exists())

    def test_duplicate_version_fails_before_network(self):
        with directory() as root:
            (root / "CHANGELOG.md").write_text("# Changelog\n\n## [0.5](url)\n")
            with patch.object(sys, "argv", ["generate", "0.5", "notes"]), \
                 patch.object(changelog.Forgejo, "pulls") as get:
                with self.assertRaises(ValueError):
                    changelog.main()
                get.assert_not_called()

    def test_git_range_ignores_prerelease_tags(self):
        with directory():
            def git(*args):
                return subprocess.check_output(["git", *args], text=True,
                                               stderr=subprocess.DEVNULL).strip()
            git("init")
            git("config", "user.name", "Test")
            git("config", "user.email", "test@example.org")
            git("commit", "--allow-empty", "-m", "First")
            first = git("rev-parse", "HEAD")
            git("tag", "0.3")
            git("commit", "--allow-empty", "-m", "Second")
            second = git("rev-parse", "HEAD")
            git("tag", "0.4")
            git("tag", "0.5-rc")
            self.assertEqual(changelog.release_commits("0.5"), set())
            git("commit", "--allow-empty", "-m", "Third")
            third = git("rev-parse", "HEAD")
            self.assertEqual(changelog.release_commits("0.5"), {third})
            self.assertEqual(changelog.release_commits("0.4", "0.4"), {second})
            self.assertEqual(changelog.release_commits("0.4.0", "0.4"), {second})
            self.assertEqual(changelog.release_commits("0.3", "0.3"), {first})


if __name__ == "__main__":
    unittest.main()
