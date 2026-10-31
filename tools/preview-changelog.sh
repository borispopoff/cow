#!/bin/sh

set -eu

render_all=false
case "${1:-}" in
	"") ;;
	-a|--all) render_all=true ;;
	-h|--help)
		echo "usage: $0 [-a|--all]"
		exit 0
		;;
	*)
		echo "usage: $0 [-a|--all]" >&2
		exit 1
		;;
esac
[ "$#" -le 1 ] || {
	echo "usage: $0 [-a|--all]" >&2
	exit 1
}

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repository_dir=$(dirname "$script_dir")
version=$(sed -n 's/^VERSION=//p' \
	"$repository_dir/tools/cow-version-str.sh")
preview_dir=$(mktemp -d "${TMPDIR:-/tmp}/cow-changelog.XXXXXX")
release_notes="$preview_dir/release-notes.md"
changelog="$preview_dir/CHANGELOG.md"
cp "$repository_dir/CHANGELOG.md" "$changelog"

(
	cd "$repository_dir"
	tools/generate-changelog.sh "$version" "$release_notes" "$changelog"
)

printf 'Changelog preview: %s\n' "$changelog"
printf 'Release notes preview: %s\n' "$release_notes"

render_file=$release_notes
$render_all && render_file=$changelog

if [ -t 1 ]; then
	if command -v glow >/dev/null 2>&1; then
		glow "$render_file"
	elif command -v mdcat >/dev/null 2>&1; then
		mdcat "$render_file"
	elif command -v nix >/dev/null 2>&1; then
		nix shell nixpkgs#glow --command glow -t "$render_file"
	else
		less "$render_file"
	fi
fi
