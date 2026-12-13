#!/bin/bash
# Detect drift in the two possible providers of the bridge's C++ imports.
set -euo pipefail
export LC_ALL=C
bin=${ANDROID_HOME:-$HOME/Library/Android/sdk}/ndk/28.2.13676358/toolchains/llvm/prebuilt/darwin-x86_64/bin
providers=$("$bin/llvm-readelf" -d "$1" | awk '/NEEDED/ && /\[(librive|libc\+\+_shared)\.so\]/ {print $NF}')
if [[ $providers != $'[librive.so]\n[libc++_shared.so]' ]]; then
  echo "Unexpected C++ provider order: $providers" >&2
  exit 1
fi
digest=$(comm -12 <("$bin/llvm-nm" -D -u -j "$1" | sort -u) \
                  <("$bin/llvm-nm" -D --defined-only -j "$2" | sort -u) | shasum -a 256)
if [[ ${digest%% *} != 31912c26c11547651ce216b19e6e22d8115af8805222ea34d00b8fdddc3b26fd ]]; then
  echo 'C++ imports changed. Recheck the 34 symbols also exported by the pinned librive.so.' >&2
  exit 1
fi
