#!/bin/sh
# Standalone offline regression check for release tooling.
set -eu
exec python3 "$(dirname "$0")/changelog.py"
