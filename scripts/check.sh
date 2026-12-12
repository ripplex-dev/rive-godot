#!/bin/bash
# Read only the sample's container. Use a new directory per launch.
set -euo pipefail
case ${1:-} in android|ios) ;; *) echo 'usage: bash scripts/check.sh android|ios DEVICE OUTPUT'; exit 2;; esac
app=dev.riveatlas.sample
mkdir -p "$3"
if [[ $1 == android ]]; then
  pid=$(adb -s "$2" shell pidof "$app")
else
  pid=$(xcrun devicectl device info processes --device "$2" | awk '/\/Atlas.app\/Atlas[[:space:]]*$/ {print $1}')
fi
[[ $pid =~ ^[1-9][0-9]*$ ]] || { echo 'sample process not found'; exit 1; }
for f in atlas.txt atlas{0,15,39,63,91}.png tiles.png; do
  if [[ $1 == android ]]; then
    adb -s "$2" exec-out run-as "$app" cat "files/$f" > "$3/$f"
  else
    xcrun devicectl device copy from --device "$2" --domain-type appDataContainer \
      --domain-identifier "$app" --source "Documents/$f" --destination "$3/$f"
  fi
done
python3 scripts/report.py "$1" "$3" "$pid"
python3 scripts/pixels.py "$3"
shasum -a 256 "$3"/atlas*.png "$3/tiles.png"
