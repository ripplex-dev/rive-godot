#!/bin/bash
set -euo pipefail
grep -E '(LICENSE|COPYRIGHT)$' SHA256SUMS | shasum -a 256 -c - >&2
for f in deps/{godot.LICENSE,cpp.LICENSE,runtime/LICENSE,unity.LICENSE,godot.COPYRIGHT}; do
  printf '\n===== %s =====\n' "${f#deps/}"
  cat "$f"
done
echo 'This software is based in part on the work of the Independent JPEG Group.'
while read -r digest path; do
  file=deps/notices/$path
  if [[ ! -f $file ]]; then
    mkdir -p "${file%/*}"
    curl -fsSL --retry 2 "https://raw.githubusercontent.com/$path" -o "$file.part.$$"
    echo "$digest  $file.part.$$" | shasum -a 256 -c - >&2
    mv "$file.part.$$" "$file"
  fi
  echo "$digest  $file" | shasum -a 256 -c - >&2
  printf '\n===== %s =====\n' "$path"
  cat "$file"
done < scripts/notices.sha256
