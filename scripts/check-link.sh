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
if [[ ${digest%% *} != 302d9f9a79edb4ed1f0c79cdf3d09fe8fb653cadb2dacacbc3d4ac7c19edec85 ]]; then
  echo 'C++ imports changed. Recheck the 32 symbols also exported by the pinned librive.so.' >&2
  exit 1
fi
