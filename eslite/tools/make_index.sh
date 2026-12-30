#!/bin/sh
# Writes the ES-lite file index: every file of Endless Sky v0.11.4 (from the
# partial clone's tree, so images and sounds that are not on disk are listed too).
# Usage: tools/make_index.sh <es-clone> <out>
set -e
git -C "$1" ls-tree -r --name-only HEAD > "$2"
wc -l < "$2"
