#!/bin/bash
set -euo pipefail
[[ ${IOS_SIMULATOR:-0} == 0 ]] || { echo 'Godot 4.8 disables Metal on Simulator. Use scripts/plugin.sh ios for a link check only.' >&2; exit 1; }
: "${PROFILE:?Development provisioning profile}" "${IDENTITY:?Apple Development identity}"
grep 'ios.zip$' SHA256SUMS | shasum -a 256 -c -
RIVE_DIAGNOSTICS=1 bash scripts/plugin.sh ios
bash scripts/assets.sh
app=build/Atlas.app
fw=$app/Frameworks/riveatlas.framework
mkdir -p "$fw" build/home
unzip -qo deps/ios.zip '*.xcframework/ios-arm64/*.a' -d build/apple
cp ios/Info.plist "$app/"
cp build/ios/THIRD_PARTY_NOTICES.txt "$app/"
cp build/ios/sample/riveatlas.dylib "$fw/riveatlas"
plutil -create xml1 "$fw/Info.plist"
for pair in CFBundleIdentifier:dev.riveatlas.sample.bridge CFBundleExecutable:riveatlas CFBundleName:riveatlas CFBundlePackageType:FMWK CFBundleVersion:1 CFBundleShortVersionString:1.0 MinimumOSVersion:18.0; do
  plutil -insert "${pair%:*}" -string "${pair#*:}" "$fw/Info.plist"
done
HOME=$PWD/build/home /Applications/Godot.app/Contents/MacOS/Godot --headless --script ios/pack.gd
xcrun -sdk iphoneos clang++ -target arm64-apple-ios18.0 ios/plugins.cpp \
  build/apple/{libgodot.ios.release,libgodot_camera.ios.release,MoltenVK,AccessKit}.xcframework/ios-arm64/*.a \
  -L"$(xcode-select -p)/Toolchains/XcodeDefault.xctoolchain/usr/lib/swift/iphoneos" \
  -L"$(xcrun -sdk iphoneos --show-sdk-path)/usr/lib/swift" -Wl,-ObjC -Wl,-rpath,@executable_path/Frameworks \
  -framework ImageIO -framework Metal -framework MetalKit -framework MetalFX -framework IOSurface -framework Foundation \
  -framework CoreGraphics -framework CoreText -framework AudioToolbox -framework AVFoundation -framework UIKit \
  -framework QuartzCore -framework CoreMotion -framework GameController -framework OpenGLES -framework Security \
  -framework CoreMedia -framework CoreVideo -framework SystemConfiguration -lz -liconv -o "$app/Atlas"
cp "$PROFILE" "$app/embedded.mobileprovision"
team=$(security cms -D -i "$PROFILE" | plutil -extract TeamIdentifier.0 raw -)
ent=build/entitlements.plist
plutil -create xml1 "$ent"
plutil -insert application-identifier -string "$team.dev.riveatlas.sample" "$ent"
/usr/libexec/PlistBuddy -c "Add :com.apple.developer.team-identifier string $team" "$ent"
plutil -insert get-task-allow -bool YES "$ent"
codesign -fs "$IDENTITY" "$fw"
codesign -fs "$IDENTITY" --entitlements "$ent" "$app"
codesign --verify --deep --strict "$app"
