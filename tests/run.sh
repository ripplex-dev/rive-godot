#!/bin/bash
set -euo pipefail
for f in scripts/*.sh; do bash -n "$f"; done
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
PYTHONPYCACHEPREFIX="$tmp/cache" python3 -m compileall -q scripts
mkdir -p "$tmp/addons/rive"
cp example/addons/rive/*.gd "$tmp/addons/rive/"
cp example/rating.gd tests/*.gd "$tmp/"
touch "$tmp/project.godot" "$tmp/rating.riv"
"${GODOT:-godot}" --headless --path "$tmp" --import > "$tmp/log" 2>&1 || { cat "$tmp/log"; exit 1; }
"${GODOT:-godot}" --headless --path "$tmp" --quit-after 180 --script test.gd 2>&1 | tee -a "$tmp/log"
if grep -E 'ERROR:|SCRIPT ERROR|ObjectDB instances were leaked' "$tmp/log"; then exit 1; fi
grep -qx 'Host checks passed' "$tmp/log"
