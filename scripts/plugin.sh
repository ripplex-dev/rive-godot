#!/bin/bash
set -euo pipefail
case ${1:-} in android|ios) ;; *) echo 'usage: bash scripts/plugin.sh android|ios'; exit 2;; esac
export ANDROID_HOME=${ANDROID_HOME:-$HOME/Library/Android/sdk} TMPDIR=$PWD/build/tmp
G=build/$1
ios_args=()
if [[ $1 == ios ]]; then
  sdk=iphoneos target=arm64-apple-ios18.0 archive=rive.device.a
  if [[ ${IOS_SIMULATOR:-0} == 1 ]]; then
    G=build/ios-sim
    sdk=iphonesimulator target=arm64-apple-ios18.0-simulator archive=rive.simulator.a
    ios_args=(ios_simulator=yes)
  fi
fi
out=build/atlas-v2/addons/rive
if [[ $G == build/ios-sim ]]; then out=$G/addons/rive; fi
if [[ ${RIVE_DIAGNOSTICS:-0} == 1 ]]; then out=$G/sample; fi
mkdir -p "$G" "$TMPDIR" "$out"
cp example/addons/rive/{rive.gdextension,rive_control.gd} "$out/"
cpp=e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77
runtime=d3a30b84d72cb40da768504f835a9514f287bc18
test "$(git -C deps/runtime rev-parse HEAD)" = "$runtime"
test -z "$(git -C deps/runtime status --porcelain -- include renderer)"
grep 'rive_head$' SHA256SUMS | shasum -a 256 -c -
bash scripts/notices.sh > "$G/THIRD_PARTY_NOTICES.tmp"
mv "$G/THIRD_PARTY_NOTICES.tmp" "$G/THIRD_PARTY_NOTICES.txt"
if [[ ! -f $G/$cpp ]]; then
  git -C deps/cpp archive "$cpp" | tar -x -C "$G"
  touch "$G/$cpp"
fi
scons -C "$G" -j8 platform="$1" arch=arm64 target=template_release build_profile="$PWD/profile.json" ndk_version=28.2.13676358 ${ios_args[@]:-}
# Match Unity's dynamically initialized string defaults. C++20 can coalesce
# these with read-only constexpr storage in the iOS static link.
flags=(-std=c++17 -O3 -DNDEBUG -DTHREADS_ENABLED -DGDEXTENSION -DUNIX_ENABLED
  -DWITH_RIVE_TEXT -DWITH_RIVE_LAYOUT -DWITH_RIVE_AUDIO -DWITH_RIVE_SCRIPTING
  -DEXTERNAL_RIVE_AUDIO_ENGINE -DMA_NO_DEVICE_IO -DMA_NO_RESOURCE_MANAGER -DWITH_RIVE_SCRIPTING_LUAU
  -I$G/include -I$G/gen/include -I$G/gdextension -Ideps/runtime/include -Ideps/runtime/renderer/include -Ideps/runtime/renderer)
if [[ ${RIVE_DIAGNOSTICS:-0} == 1 && ${RIVE_SAMPLE:-stage} != rating ]]; then
  flags+=("-DATLAS_SHA256=\"$(shasum -a 256 src/atlas.cpp | cut -d' ' -f1)\"")
fi
if [[ $1 == ios ]]; then
  grep "deps/$archive$" SHA256SUMS | shasum -a 256 -c -
  xcrun nm -arch arm64 -gU "deps/$archive" 2>"$G/nm.log" | xcrun c++filt > "$G/rive.symbols"
else
  grep 'librive.so$' SHA256SUMS | shasum -a 256 -c -
  ndk=$ANDROID_HOME/ndk/28.2.13676358/toolchains/llvm/prebuilt/darwin-x86_64
  "$ndk/bin/llvm-nm" -DC --defined-only deps/librive.so > "$G/rive.symbols"
fi
# These definitions are gated by the same feature flags as the bridge headers.
for symbol in 'File::makeScriptingVM()' 'Artboard::audioEngine() const' 'Artboard::propagateSize()' 'Text::BreakLines('; do
  grep -Fq " T rive::$symbol" "$G/rive.symbols" || { echo "Missing Rive feature: $symbol" >&2; exit 1; }
done
if [[ $1 == ios ]]; then
  xcrun -sdk "$sdk" clang++ -target "$target" "${flags[@]}" -DIOS_ENABLED -DRIVE_METAL \
    -fobjc-arc -x objective-c++ src/atlas.cpp -x none "$G"/bin/*release*.a "deps/$archive" \
    -dynamiclib -install_name @rpath/riveatlas.framework/riveatlas -Wl,-exported_symbol,_rive_atlas_init \
    -framework ImageIO -framework Metal -framework Foundation -framework CoreGraphics -framework CoreText \
    -framework AudioToolbox -framework AVFoundation -framework UIKit -lz -o "$out/riveatlas.dylib"
else
  engine=build/atlas-v2/godot-4.8-stable/platform/android/java/lib/libs/release/arm64-v8a
  "$ndk/bin/aarch64-linux-android28-clang++" "${flags[@]}" -DANDROID_ENABLED -DRIVE_ANDROID -DRIVE_VULKAN \
    -fPIC -shared src/atlas.cpp "$G"/bin/*release*.a -Ldeps -lrive -lvulkan -llog -Wl,-z,defs \
    "$engine/libgodot_android.so" \
    -Wl,--version-script=android/exports.map -Wl,-rpath,'$ORIGIN' -o "$out/libriveatlas.so"
  test "$("$ndk/bin/llvm-nm" -D --defined-only -j "$out/libriveatlas.so")" = rive_atlas_init
  bash scripts/check-link.sh "$out/libriveatlas.so" "$engine/libc++_shared.so"
  cp deps/librive.so "$out/"
  # Package the same engine that resolved the bridge's queue-lock symbol.
  grep 'aar$' SHA256SUMS | shasum -a 256 -c -
  cp deps/godot-lib.4.8.stable.template_release.aar build/atlas-v2/godot.tmp.aar
  zip -qd build/atlas-v2/godot.tmp.aar 'jni/*'
  mkdir -p build/atlas-v2/jni/arm64-v8a
  cp -p "$engine"/{libgodot_android,libc++_shared}.so build/atlas-v2/jni/arm64-v8a/
  (cd build/atlas-v2 && zip -Xq godot.tmp.aar jni/arm64-v8a/{libgodot_android,libc++_shared}.so)
  mv build/atlas-v2/godot.tmp.aar build/atlas-v2/godot.aar
fi
