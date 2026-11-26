#!/bin/sh
# The session mounts .git read-only; keep this project's history in .local-git.
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
exec git --git-dir="$root/.local-git" --work-tree="$root" "$@"
