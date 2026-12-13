#!/bin/bash
# Build the ARM64 native part of the 4.8 Android template once, before plugin.sh.
set -euo pipefail
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk} TMPDIR=$PWD/build/tmp
mkdir -p "$TMPDIR" build/atlas-v2
src=build/atlas-v2/godot-4.8-stable
archive=build/godot.tar.gz
if [[ ! -f $archive ]]; then
  curl -fL https://codeload.github.com/godotengine/godot/tar.gz/refs/tags/4.8-stable -o "$archive.part"
  mv "$archive.part" "$archive"
fi
echo "74132e9628bb6ca0875109f10db5ac919b7e458b35d532f09e26a3194146021d  $archive" | shasum -a 256 -c -
tar -xzf "$archive" -C build/atlas-v2
patch -d "$src" -p1 < android/godot-4.8.patch
scons -C "$src" -j10 platform=android target=template_release arch=arm64 accesskit=no swappy=no use_volk=yes optimize=speed_trace
