# Rive Atlas integration guide

[Overview](README.md) · [Build the sample](#run-the-rating-example) · [Integrate the plugin](#use-it-in-your-own-project) · [API reference](#api-reference) · [Before you ship](#before-you-ship)

## Check this first

| Requirement | Details |
|---|---|
| Platforms | ARM64 devices only: Android on Vulkan and iOS on Metal. There is no desktop, simulator, or editor build. |
| Engine | Godot 4.8-stable, Mobile renderer, `rendering/driver/threads/thread_model=1`. |
| Android | **You must ship a patched Godot export template built from this repository.** The official template does not export the function the plugin submits GPU work through, and the plugin has no fallback. See [The Android template patch](#the-android-template-patch). |
| iOS | The official 4.8 export template works unchanged. |
| Build host | The scripts target macOS on Apple silicon and were tested nowhere else. |
| Maturity | Validated on one Android phone and one iPhone. Not ready to ship: licensing and ABI questions are open. See [Before you ship](#before-you-ship). |

Device results are in [VALIDATION.md](VALIDATION.md) and frame-rate and load-time measurements in [PERFORMANCE.md](PERFORMANCE.md). This page covers what you need to build, run, and integrate.

## Run the rating example

The quickest way to see the plugin work is the five-star rating sample, a Godot port of the [events example in rive-flutter](https://github.com/rive-app/rive-flutter/blob/05f78c2a83f83378245e804bc5d0ec489f6f0fd4/example/lib/examples/events.dart). Rive does the star hit testing and animation. Godot only listens for the `Star` event and writes its `rating` property into a label.

### 1. Install the tools

- macOS on Apple silicon, with Python 3 and `scons` on `PATH`. The plugin uses prebuilt Rive libraries from the Unity package. You don't need the Unity editor.
- Godot 4.8-stable, the official editor build, at `/Applications/Godot.app`. The iOS build uses it to write the `.pck`, and `scripts/api.py` uses it to dump the extension API.
- For Android: Android SDK platform 37 and NDK 28.2.13676358. The scripts default to Android Studio's JBR and `~/Library/Android/sdk`; set `JAVA_HOME` and `ANDROID_HOME` to override. The sample targets `minSdk` 28.
- For iOS: Xcode, an Apple Development identity in your keychain, and a development provisioning profile that covers the bundle ID `dev.riveatlas.sample` and your test iPhone. The sample requires iOS 18.0.

The exact versions used for the recorded results are listed under [Pinned inputs and toolchain](#pinned-inputs-and-toolchain).

### 2. Fetch the pinned inputs

Download `Godot_v4.8-stable_export_templates.tpz` from the [Godot 4.8-stable release page](https://github.com/godotengine/godot/releases/tag/4.8-stable) into `deps/`. Then run the following in Bash from the root of a clean checkout. Git pins the sources in this repository, and `SHA256SUMS` verifies the templates, prebuilt libraries, license files, and sample assets that the build reads from `deps/`.

```bash
set -eo pipefail
mkdir -p deps
echo 'c10b61184966c27232258c8d9a803a73d1baa311c246a1b31c540393f822c64b  /Applications/Godot.app/Contents/MacOS/Godot' | shasum -a 256 -c -
tpz=deps/Godot_v4.8-stable_export_templates.tpz
echo "b8469c093e25fab3b78c8e3e12474cd962550116ba363eac7bb83adc9c730c78  $tpz" | shasum -a 256 -c -
unzip -p "$tpz" templates/ios.zip > deps/ios.zip
unzip -p "$tpz" templates/android_source.zip > deps/android_source.zip
unzip -p deps/android_source.zip libs/release/godot-lib.template_release.aar > deps/godot-lib.4.8.stable.template_release.aar
git clone --no-checkout https://github.com/godotengine/godot-cpp.git deps/cpp
git clone --no-checkout --filter=blob:none https://github.com/rive-app/rive-runtime.git deps/runtime
git -C deps/runtime checkout --detach d3a30b84d72cb40da768504f835a9514f287bc18
git -C deps/cpp show e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77:LICENSE.md > deps/cpp.LICENSE
for f in LICENSE COPYRIGHT; do
  curl -fL "https://raw.githubusercontent.com/godotengine/godot/4.8-stable/$f.txt" -o "deps/godot.$f"
done
unity=https://raw.githubusercontent.com/rive-app/rive-unity/536ec62f5ee977c4db36b164a5c74ddce23c762e
curl -fL "$unity/.rive_head" -o deps/unity.rive_head
curl -fL "$unity/LICENSE" -o deps/unity.LICENSE
base=$unity/package/Runtime/Libraries
curl -fL "$base/Android/arm64/librive.so" -o deps/librive.so
curl -fL "$base/iOS/rive.xcframework/ios-arm64/rive.device.a" -o deps/rive.device.a
curl -fL https://raw.githubusercontent.com/rive-app/rive-flutter/05f78c2a83f83378245e804bc5d0ec489f6f0fd4/example/assets/rating.riv -o deps/rating.riv
shasum -a 256 -c SHA256SUMS
```

### 3. Build and run on your device

Choose one platform. Both examples install `dev.riveatlas.sample` and restart it if it is already running.

#### Android

Put `gradle` and `adb` on `PATH`. Run `adb devices` and set `ANDROID_SERIAL` to the serial number of your test phone.

`engine.sh` downloads the Godot 4.8-stable source, checks its SHA-256, applies the patch, and compiles the ARM64 release template. Run it once, and again whenever `android/godot-4.8.patch` changes. `android.sh` then builds the plugin against that template and assembles a debug-signed APK.

```bash
bash scripts/engine.sh
RIVE_SAMPLE=rating bash scripts/android.sh
adb -s "$ANDROID_SERIAL" install -r build/apk/outputs/apk/debug/Atlas-debug.apk
adb -s "$ANDROID_SERIAL" shell am start -S -W -n dev.riveatlas.sample/.Atlas
```

Gradle needs network access the first time it resolves dependencies. After that you can append `--offline` to the `android.sh` command.

#### iOS

Run `xcrun devicectl list devices` and set `IOS_UDID` to your iPhone's identifier. Replace the profile path and signing identity below with your own.

```bash
PROFILE=/absolute/path/to/development.mobileprovision IDENTITY='Apple Development: …' RIVE_SAMPLE=rating bash scripts/ios.sh
xcrun devicectl device install app --device "$IOS_UDID" build/Atlas.app
xcrun devicectl device process launch --device "$IOS_UDID" --terminate-existing dev.riveatlas.sample
```

### What you should see

Five stars and the caption `Tap a star to rate`. Tapping a star animates it in Rive and changes the caption to `N / 5`. Each event is also printed to the log as a `RATING` line.

On the Android test phone this was confirmed with `adb shell input tap`. On the iPhone it was confirmed only with touches injected inside Godot, on the previous plugin revision; finger taps on iOS are not yet verified. [VALIDATION.md](VALIDATION.md) has the details.

The build scripts never install or upload anything; the `adb` and `devicectl` commands above are the only steps that touch a device. Do not commit certificates, templates, third-party libraries, `.riv` files, or build output.

To run the [acceptance test](example/stage.gd), omit `RIVE_SAMPLE` from the build command. After 50 load and release cycles, tap each of the three jellyfish to toggle its animation. See [school.gd](example/school.gd) for the `Sprite2D` implementation.

## Use it in your own project

1. **Build the plugin.** Run `bash scripts/plugin.sh android` or `bash scripts/plugin.sh ios`. The Android build links against the patched template, so run `bash scripts/engine.sh` first. Output goes to `example/addons/rive/`: `libriveatlas.so` and `librive.so` for Android, `riveatlas.dylib` for iOS.
2. **Copy the addon.** Copy the built `example/addons/rive/` to `res://addons/rive/` in your project.
3. **Match the rendering settings** in [example/project.godot](example/project.godot): `rendering/renderer/rendering_method="mobile"`, `rendering/rendering_device/driver.android="vulkan"`, `rendering/rendering_device/driver.ios="metal"`, and `rendering/driver/threads/thread_model=1`.
4. **Android: replace the engine library.** `scripts/android.sh` writes `build/godot.aar`, which is the official AAR with its JNI libraries replaced by the patched `libgodot_android.so` and its `libc++_shared.so`. Use it in place of the official AAR, and put both plugin libraries in `lib/arm64-v8a`.
5. **iOS: embed the plugin as a framework.** Wrap the dylib as a signed `Frameworks/riveatlas.framework/riveatlas`, as [scripts/ios.sh](scripts/ios.sh) does. This keeps its name from clashing with Godot's statically linked dependencies.

`scripts/android.sh` and `scripts/ios.sh` rebuild the plugin into the same `example/addons/rive/` directory, and the default sample's build includes test hooks. Rerun `scripts/plugin.sh` before you copy the addon, and do not package both platforms at the same time.

Exporting from the Godot editor is untested. The samples are packaged by the scripts with an explicit extension list and a native host project. The `.gdextension` file lists libraries for `android.arm64` and `ios.arm64` only, so there is nothing for the editor or a desktop build to load.

### Display an atlas tile with Sprite2D

This shows the required call order with a `Sprite2D` that already exists. [example/school.gd](example/school.gd) is the tested version.

```gdscript
var atlas := RiveAtlas.new()

func _ready():
	var texture := atlas.open(FileAccess.get_file_as_bytes("res://jellyfish_test.riv"), 3)
	if not texture:
		return
	var blend := CanvasItemMaterial.new()
	blend.blend_mode = CanvasItemMaterial.BLEND_MODE_PREMULT_ALPHA
	sprite.texture = texture
	sprite.region_enabled = true
	sprite.region_rect = atlas.region(0)
	sprite.material = blend
	atlas.set_bool(0, "BodyisHover", true)

func _process(delta):
	atlas.advance(minf(delta, 0.1))

func _exit_tree():
	sprite.texture = null
	atlas.close()
```

### Rules that apply to every call

- **Stay on the render thread.** Create, call, close, and drop the last reference to a `RiveAtlas` on Godot's render thread. With `thread_model=1` the main thread qualifies. Never hand the object to a background task.
- **Advance once per frame.** Call `advance(seconds)` exactly once per frame for each atlas, and advance before the first frame is sampled.
- **Treat the texture as read-only.** Sample it like any `Sprite2D` texture. Do not write to it or free its RID yourself.
- **Never read the atlas back while it is open.** `get_image()` and `texture_get_data()` change the Vulkan image layout. The acceptance script reads the atlas only after its last draw and closes it immediately, without advancing or sampling it again.
- **Release sprites, then close.** On exit, clear every sprite's reference to the texture, then call `close()`. The old texture cannot be used afterwards.
- **Load only files you trust.** The `.riv` bytes go straight to the Rive runtime.

## API reference

Actor indices start at 0. Methods that take an actor index require an open session, a valid index, and a call from the render thread.

### Session

| Method | Behavior |
|---|---|
| `open(bytes, count, artboard := "", state_machine := "", background := false, tile_size := 512) -> Texture2DRD` | Creates `count` instances (1 to 16) of the same artboard. Empty names select the default artboard and its first state machine. Returns `null` on failure. Call `close()` before opening again on the same object. |
| `region(index) -> Rect2` | The tile's rectangle in the atlas, for `Sprite2D.region_rect`. |
| `advance(seconds) -> bool` | Advances every state machine and renders all tiles in one flush. Accepts 0 to 1 second. If GPU submission fails, it closes the session and returns `false`. |
| `reset_actor(index) -> bool` | Rebuilds one instance in its tile and keeps the file, the texture, and the other actors. |
| `close()` | Waits for submitted work, then frees the actors, file, render target, context, and RD texture. Safe to call more than once. |

Atlas layout: tiles are squares of `tile_size` pixels (64 to 512) with a 2-pixel transparent margin on every side. The grid has `ceil(sqrt(count))` columns, so three 512-pixel tiles produce a 1032×1032 texture. Each artboard is drawn centered with contain fit. By default the artboard's own background fill is hidden and its child shapes are kept; pass `background = true` to keep it. Draw the texture with premultiplied-alpha blending.

GPU work goes through Godot's own queue on both platforms. The plugin cycles through three command slots and reuses one only after its work has completed. On Vulkan it returns the image to the fragment-sampling layout before handing the atlas back, and `close()` waits for the shared queue to go idle.

If the last reference is dropped on the wrong thread, the destructor logs an error and deliberately leaks the open session instead of destroying GPU resources across threads.

`reset_actor` takes effect on the next `advance`. It clears that instance's inputs, bindings, and undelivered events, so it is no substitute for a normal animation transition. When you use the control, call `control.reset_actor()` instead: it cancels active gestures and ignores the later release of the old touches before it resets the instance. A custom host has to end its gestures itself.

### State machine inputs

| Method | Behavior |
|---|---|
| `set_bool(index, name, value) -> bool` | `false` if the input does not exist. |
| `set_number(index, name, value) -> bool` | `false` if the input does not exist or the value is not finite. |
| `fire(index, name) -> bool` | Fires a trigger input. |
| `input_value(index, name) -> Variant` | The value of a boolean or number input, or `null`. |
| `animations(index) -> PackedStringArray` | Names of the animations playing now. There can be one per layer. These are not input values or state names. |

A successful write does not mean the transition has happened. [PERFORMANCE.md](PERFORMANCE.md#a-boolean-input-is-not-a-receipt-for-a-finished-transition) records a case where a re-enabled boolean took effect much later than expected.

### View model properties

Each instance is bound to its own default view model instance when the file provides one.

| Method | Behavior |
|---|---|
| `read_property(index, path) -> Variant` | Reads a boolean, number, string, enum (as its name), or color (as a Godot `Color`). `null` on failure. |
| `write_property(index, path, value) -> bool` | Writes the same types. An enum accepts only one of its declared names. `false` on failure. |
| `fire_property(index, path) -> bool` | Fires a view model trigger. |

Paths use Rive's `/` separator.

### Events

`rive_event(index: int, name: String, properties: Dictionary, delay: float)` reports a Rive event with its number, string, boolean, and color custom properties and its raw delay in seconds.

`advance` copies the pending reports before it advances and emits the signals synchronously after the GPU work is submitted. An event raised during one `advance` therefore arrives on the next one. The host decides what to do with `delay`. The plugin never opens URLs.

### Input

The simplest route is [rive_control.gd](example/addons/rive/rive_control.gd). Give an instance a size, call `attach(atlas, texture, index)`, and connect `atlas.rive_event`. This fragment is condensed from [example/rating.gd](example/rating.gd), which is the version that is built and tested:

```gdscript
extends Node2D

const RiveControl = preload("res://addons/rive/rive_control.gd")
var atlas := RiveAtlas.new()
var stars := RiveControl.new()

func _ready():
	add_child(stars)
	stars.size = get_viewport_rect().size
	var texture := atlas.open(FileAccess.get_file_as_bytes("res://rating.riv"), 1)
	if stars.attach(atlas, texture):
		atlas.rive_event.connect(_event)

func _event(index: int, event: String, properties: Dictionary, delay: float):
	if properties.has("rating"):
		print("%d / 5" % properties.rating)

func _process(delta):
	if not atlas.advance(minf(delta, 0.1)):
		stars.detach()
		set_process(false)

func _exit_tree():
	stars.detach()
	atlas.close()
```

The control draws its tile as a centered square and takes input only inside that square; the area around it passes input through. It handles touch IDs, mouse hover and buttons, dragging, the wheel, pan gestures, and keyboard focus. It cancels unfinished gestures when the app loses focus or pauses and when the control is hidden or leaves the tree. It ignores Godot's emulated input events, so do not feed the same touch to Rive a second time as a mouse pointer.

When several controls share one atlas, the host still advances it once per frame. Before closing, call `detach()` on each control.

A custom host calls these directly:

| Method | Behavior |
|---|---|
| `pointer(index, phase, point, id := 0, button := 0, time := 0.0) -> int` | `phase` is `"down"`, `"move"`, `"up"`, `"exit"`, or `"cancel"`. Returns Rive's hit result: 0 for none, 1 for hit, 2 for an opaque hit. `"cancel"` and rejected arguments return 0. |
| `hit_test(index, point) -> bool` | Whether the point is over a listener area. |
| `scroll(index, point, delta, time := 0.0) -> int` | `delta` is how far the content moves, in tile pixels. Returns the hit result. |
| `key_input(index, key, modifiers, pressed, repeat := false) -> bool` | `key` is a Rive key code from 0 to 348. `modifiers` is a bit mask: 1 shift, 2 control, 4 alt, 8 meta. |
| `text_input(index, text) -> bool` | Passes committed text. |

`point` is in tile pixels with the origin at the tile's top-left corner; do not add the atlas offset. The plugin inverts the centered contain fit for you. Keep forwarding moves and the final `up` or `cancel` after a drag leaves the tile. The control uses pointer ID 0 for the mouse and IDs from 1 for touches, with buttons 0, 1, and 2 for primary, secondary, and middle. `time` is in seconds.

## The Android template patch

[android/godot-4.8.patch](android/godot-4.8.patch) adds one native entry point to Godot 4.8, `rive_godot_vk_submit_v1`. The engine checks that the caller is on the render thread and that the queue is its main queue. It then submits the command buffer while holding that queue's `submit_mutex`, or waits for the queue to go idle when both the command buffer and the fence are null. When Godot maps background uploads or presentation to the same Vulkan queue as Rive, all three operations use that queue's lock.

The official template has no such symbol, and the plugin will not fall back to submitting without the lock. Any other extension that calls Vulkan directly must follow the same queue synchronization rule on its own. The lock does nothing for image layouts or resource lifetimes.

[scripts/engine.sh](scripts/engine.sh) verifies the 4.8-stable source archive, builds with NDK 28.2.13676358 instead of upstream's default NDK 29, and produces the ARM64 `template_release` library with AccessKit and Swappy disabled. The patch also makes the engine request `VK_KHR_shader_float_controls` when the device offers it. The sample replaces only the JNI libraries in the official AAR and keeps its Java host. A product that depends on AccessKit or Swappy has to integrate them separately and retest.

## Pinned inputs and toolchain

| Input | Pin |
|---|---|
| Godot editor | 4.8-stable official build `6b1d9928d`, SHA-256 `c10b6118…c64b` |
| Godot export templates | `Godot_v4.8-stable_export_templates.tpz`, SHA-256 `b8469c09…0c78` |
| Godot source for the Android template | tag `4.8-stable`, archive SHA-256 `74132e96…021d`, checked by `scripts/engine.sh` |
| godot-cpp | `e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77` |
| Rive Runtime headers and test assets | `d3a30b84d72cb40da768504f835a9514f287bc18` |
| Prebuilt Rive libraries | rive-unity `536ec62f5ee977c4db36b164a5c74ddce23c762e`, package `0.5.3-canary.326` |
| Rating sample asset | rive-flutter `05f78c2a83f83378245e804bc5d0ec489f6f0fd4` |

The full digests are in the fetch commands above, in `SHA256SUMS`, and in `scripts/engine.sh`.

The recorded results were produced on macOS arm64 with Xcode 27.2 (27B52), Python 3.13, and SCons 4.11.1. The Android side used SDK 37, NDK 28.2.13676358, JBR 25.0.4, Gradle 9.8.2, AGP 9.4.1, and Kotlin 2.4.21. Signed artifacts are not expected to reproduce byte for byte.

`scripts/plugin.sh` exports and compiles the godot-cpp bindings separately for each platform. If you change the godot-cpp pin or `profile.json`, move your local `build/` directory aside first.

### The bindings target the 4.5 API, checked against 4.8

The bindings use the Godot 4.5-stable single-precision API that ships with godot-cpp. After an Android build, run `python3 scripts/api.py`. It dumps the extension API from the official 4.8 editor with `--headless --dump-extension-api` and compares it with `build/android/gdextension/extension_api.json`, the file the build actually used.

The check covers only what the bridge calls directly: 12 methods on `RenderingServer`, `RenderingDevice`, `RDTextureFormat`, and `Texture2DRD` (the original 11 plus `add_shareable_format`) and 14 enum values. Their hashes and values match. No other API has been checked, and the plugin still declares 4.8 as its minimum version.

## What is not supported

This is not a promise of compatibility with everything the Rive editor can author. Missing today:

- The system soft keyboard and IME composition
- An accessibility tree
- Replacing list, image, or artboard bindings
- Loading external assets
- Dedicated host interfaces for audio or scripting
- More than one artboard and state machine per atlas
- Responsive layout changes at run time

Not tested at all: tearing down and recreating the native host, suspend and resume, device loss, long-term memory trends, other GPUs, desktop, and simulators. [VALIDATION.md](VALIDATION.md) lists what was and was not exercised.

## Before you ship

### Test hooks and build output

`live_counts()`, `footprint_kib()`, `source_hash()`, and the Metal queue log line exist only in the acceptance sample's build. A standalone `scripts/plugin.sh` build and the rating sample do not contain them.

### ABI match with the prebuilt Rive library is only partly proven

The plugin compiles against Rive Runtime headers and links the prebuilt library from the rive-unity package `0.5.3-canary.326`. The [`.rive_head` in rive-unity](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/.rive_head) and the [`.rive_head` in rive-runtime](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/.rive_head) both read `2366806afac27823232c8f638df632142aea2565`. The commit IDs of the two public repositories cannot be compared directly.

Every build checks both markers, the library digests, the Runtime source checkout, and the presence of text, layout, Luau, and external-audio symbols on both platforms. `Artboard::audioEngine()` corresponds to `EXTERNAL_RIVE_AUDIO_ENGINE`, which affects `m_audioEngine`. `File::makeScriptingVM()` corresponds to `WITH_RIVE_SCRIPTING_LUAU`, which affects `m_scriptedInterpolatorsInitialized`. The remaining audio macros follow `premake5_v2.lua` from the same revision.

Symbols cannot prove that every type layout, compile switch, and static inline definition matches. A final answer needs the upstream build manifest or a rebuild of the library from the same source.

### Third-party notices are incomplete

Both samples bundle `THIRD_PARTY_NOTICES.txt`, which contains the four top-level licenses below and Godot's `COPYRIGHT.txt`. For your own integration, take it from `build/android/` or `build/ios/`. It does not cover the full dependency closure. The prebuilt library visibly contains Luau, Yoga, SheenBidi, and miniaudio, for example, and their exact versions and notice requirements still have to be established.

The top-level licenses of [Godot](https://github.com/godotengine/godot/blob/4.8-stable/LICENSE.txt), [godot-cpp](https://github.com/godotengine/godot-cpp/blob/e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77/LICENSE.md), [Rive Runtime](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/LICENSE), and [Rive Unity](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/LICENSE) are all MIT. Before release you still have to keep the copyright and license texts, check which terms apply to distributing the Unity prebuilt library outside Unity, and review its embedded dependencies and the third-party notices of the Godot template.

### The sample assets are not cleared for redistribution

- `rating.riv` comes from the rive-flutter example linked above.
- `jellyfish_test.riv`, `click_event.riv`, `light_switch.riv`, and `drag_event.riv` come from `tests/unit_tests/assets/` in Rive Runtime.

None of them has a separate redistribution grant, and the right to redistribute the jellyfish artwork and its embedded assets on their own is unconfirmed. They are for local testing only. Replace them with your own assets or obtain permission before any public release, and do not ship this repository's acceptance package or sample assets with a product.

### This repository has no license

No license has been chosen for the code in this repository itself.
