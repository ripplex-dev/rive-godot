#!/bin/bash
set -euo pipefail
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk}
export JAVA_HOME=${JAVA_HOME:-/Applications/Android Studio.app/Contents/jbr/Contents/Home}
grep 'aar$' SHA256SUMS | shasum -a 256 -c -
RIVE_DIAGNOSTICS=1 bash scripts/plugin.sh android
bash scripts/assets.sh
cp build/android/THIRD_PARTY_NOTICES.txt build/assets/
cp deps/godot-lib.4.8.stable.template_release.aar build/godot.aar
zip -qd build/godot.aar 'jni/*'
mkdir -p build/jni/arm64-v8a
cp build/godot-4.8-stable/platform/android/java/lib/libs/release/arm64-v8a/{libgodot_android,libc++_shared}.so build/jni/arm64-v8a/
(cd build && zip -q godot.aar jni/arm64-v8a/{libgodot_android,libc++_shared}.so)
mkdir -p build/libs/arm64-v8a
cp example/addons/rive/{librive,libriveatlas}.so build/libs/arm64-v8a/
layer=libVkLayer_khronos_validation.so
rm -f "build/libs/arm64-v8a/$layer" build/assets/_cl_
if [[ ${VALIDATE_VULKAN:-0} == 1 ]]; then
  echo "7d36b66e72fd11270fba96de10002256ba95c8408047a8167e636673c16760ae  deps/$layer" | shasum -a 256 -c -
  cp "deps/$layer" build/libs/arm64-v8a/
  # Godot's _cl_ format: little-endian argument count, byte length, UTF-8.
  printf '\001\000\000\000\020\000\000\000--gpu-validation' > build/assets/_cl_
fi
gradle -p android -Dorg.gradle.jvmargs=-Xmx4g assembleDebug "$@"
