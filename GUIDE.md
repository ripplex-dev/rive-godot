# Rive Atlas integration guide

[Overview](README.md) · [Build the sample](#run-the-rating-example) · [Integrate the plugin](#use-it-in-your-own-project) · [API reference](#api-reference) · [Before you ship](#before-you-ship)

## Check this first

| Requirement | Details |
|---|---|
| Platforms | ARM64 devices only: Android on Vulkan and iOS on Metal. No desktop or editor support. The iOS Simulator target is a link check only. |
| Engine | Godot 4.8-stable, Mobile renderer, `rendering/driver/threads/thread_model=1`. |
| Android | **You must ship a patched Godot export template built from this repository.** The official template does not export the function the plugin submits GPU work through, and the plugin has no fallback. See [The Android template patch](#the-android-template-patch). |
| iOS | The official 4.8 export template works unchanged. |
| Build host | The scripts target macOS on Apple silicon and were tested nowhere else. |
| Maturity | Experimental. Vulkan v2 passed on one OPPO with and without validation. The iPhone validation runs predate the per-frame Metal autorelease pool. See [Before you ship](#before-you-ship). |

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
curl -fL "$base/iOS/rive.xcframework/ios-arm64_x86_64-simulator/rive.simulator.a" -o deps/rive.simulator.a
curl -fL https://raw.githubusercontent.com/rive-app/rive-flutter/05f78c2a83f83378245e804bc5d0ec489f6f0fd4/example/assets/rating.riv -o deps/rating.riv
shasum -a 256 -c SHA256SUMS
bash scripts/notices.sh > /dev/null
```

The last command downloads the pinned license texts to `deps/notices/`. Plugin builds fetch missing texts automatically and verify cached files even when offline. If a cached file fails verification, remove that file and rerun the command. Do not update a digest without reviewing the upstream change.

### Simulator link check

`IOS_SIMULATOR=1 bash scripts/plugin.sh ios` builds the ARM64 simulator plugin in `build/ios-sim/addons/rive/`. It needs no provisioning profile. This checks compilation and linking only. Godot 4.8 disables both Metal and Vulkan for Simulator in `platform/ios/detect.py`. The pinned simulator template also contains only x86_64 Godot objects despite its directory name. The sample cannot run there.

### 3. Build and run on your device

Choose one platform. Both examples install `dev.riveatlas.sample` and restart it if it is already running.

#### Android

Put `adb` on `PATH`. Run `adb devices` and set `ANDROID_SERIAL` to the serial number of your test phone. The included Gradle wrapper verifies the Gradle 9.8.2 distribution checksum.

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

On the OPPO and iPhone 16, a tester held star 1 while pressing star 5 with a second finger, released both, then tapped 2 and 4. Each rating fired once on both phones. See the [device results](VALIDATION.md#physical-two-finger-rating-on-both-phones).

To record a new trial, add `rive/trace_contacts=true` under `[application]` in `example/project.godot` before building. Only this opt-in mode writes `user://rating.txt`. Use `scripts/touches.py` from the same revision as the installed sample. The demo closes on pause and starts a fresh rating on resume. It tries one fresh atlas after a failed advance per foreground session. This does not recover a lost GPU device.

The build scripts never install or upload anything; the `adb` and `devicectl` commands above are the only steps that touch a device. Do not commit certificates, templates, third-party libraries, `.riv` files, or build output.

To run the [acceptance test](example/stage.gd), omit `RIVE_SAMPLE` from the build command. After 50 load and release cycles, tap each of the three jellyfish to toggle its animation. See [school.gd](example/school.gd) for the `Sprite2D` implementation.

## Use it in your own project

1. **Build the plugin.** Run `bash scripts/plugin.sh android` or `bash scripts/plugin.sh ios`. For Android, run `bash scripts/engine.sh` first to build the v2 template. The addon contains `libriveatlas.so` and `librive.so` for Android, `riveatlas.dylib` for iOS.
2. **Copy the addon.** Copy `build/atlas-v2/addons/rive/` to `res://addons/rive/` in your project. Do not reuse old binaries under `example/`.
3. **Match the rendering settings** in [example/project.godot](example/project.godot): `rendering/renderer/rendering_method="mobile"`, `rendering/rendering_device/driver.android="vulkan"`, `rendering/rendering_device/driver.ios="metal"`, and `rendering/driver/threads/thread_model=1`.
4. **Android: replace the engine library.** `bash scripts/plugin.sh android` also writes `build/atlas-v2/godot.aar` using the same patched engine it linked against. Use it in place of the official AAR, and put both plugin libraries in `lib/arm64-v8a`. No sample build or sample assets are needed.
5. **iOS: embed the plugin as a framework.** Wrap the dylib as a signed `Frameworks/riveatlas.framework/riveatlas`, as [scripts/ios.sh](scripts/ios.sh) does. This keeps its name from clashing with Godot's statically linked dependencies.

Sample builds write native libraries to `build/android/sample/` or `build/ios/sample/` and leave the standalone addon alone. Both sample packagers use `build/assets/`, so run them one at a time.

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
- **Never read the atlas back between draws.** `get_image()` and `texture_get_data()` change the Vulkan image layout. If the tracker remains in transfer mode, v2 rejects the next submission, `advance()` returns `false` and the session closes. The acceptance script reads the atlas only after its last draw and closes it immediately, without advancing or sampling it again.
- **Release sprites, then close.** On exit, clear every sprite's reference to the texture, then call `close()`. The old texture cannot be used afterwards.
- **Load only files you trust.** The `.riv` bytes go straight to the Rive runtime.

## API reference

Actor indices start at 0. Methods that take an actor index require an open session, a valid index, and a call from the render thread.

### Share a file across sessions

Acquire and release `RiveFile`, `RiveAtlas` and `RiveModel` on the render thread. Keep a strong reference in the host across a gap between screens. There is no background import or automatic retention budget.

```gdscript
var file := RiveFile.acquire(bytes, "panel:v3", assets)
if not file: return
var next := RiveAtlas.new()
var output := next.open_file(file, 1)
if not output or not next.advance(0):
    next.close()
    return
# Present output. On exit clear the view's texture first, then:
next.close()
file = null
```

`acquire(bytes, cache_id := "", assets := {})` shares the import, its factory and one three-slot submission ring. Each session has independent actors and a separate target. A nonempty ID identifies **both** the file and every external asset version. A live hit ignores new data. Use a new ID for any change or omit the ID to bypass lookup. The lookup holds no strong reference. Keep the returned handle directly to avoid reading bytes again.

Supply image, font and audio bytes as a dictionary of `PackedByteArray` values keyed by numeric asset ID or Rive unique filename, in that order. An absent entry falls back to embedded data. Missing external media or an explicit override that fails decoding rejects the import. Resolve downloads before calling `acquire`. The plugin copies external bytes and does not own the caller's dictionary.

### Session

| Method | Behavior |
|---|---|
| `open(bytes, count, artboard := "", state_machine := "", background := false, tile_size := 512) -> Texture2DRD` | Creates `count` instances (1 to 16) of the same artboard. Empty names select the default artboard and its first state machine. Returns `null` on failure. Call `close()` before opening again on the same object. |
| `region(index) -> Rect2` | The tile's rectangle in the atlas, for `Sprite2D.region_rect`. |
| `open_file(file, count, ...)` | Same options as `open`, using an existing `RiveFile`. `open(bytes, ...)` still makes a private import. |
| `advance(seconds, render := true) -> bool` | Advances all actors by 0 to 1 second. If requested, renders the entire atlas when dirty. A failed submission closes that session. Reacquire the file and recreate affected sessions after failure. |
| `reset_actor(index) -> bool` | Rebuilds one instance in its tile and keeps the file, the texture, and the other actors. |
| `close()` | Drains work, invalidates the wrapper, returns or frees the target and drops the session's file reference. Other owners keep the file alive. Safe to repeat. |

Use either manual `advance` or one [orchestrator](example/addons/rive/rive_orchestrator.gd) node. `track(atlas, views)` weakly registers one atlas with its CanvasItem or Node3D views. Hidden views keep simulation and signals running. An empty array requests offscreen rendering. It calls `advance(delta, false)` before `render_pending()` on visible targets. `untrack(atlas)` before closing; handle `failed(atlas)`. Visibility means tree visibility, not camera occlusion. `set_always_draw(true)` bypasses change detection. `draw_count()` counts successful session draws, excluding pool clears.

`open_tiles(file, sizes, artboard := "", state_machine := "", background := false, single_padding := 0)` accepts 1–16 integral rectangles in a `PackedVector2Array`, each dimension 64–512. One tile uses 0–8 pixels padding; multiple tiles use 2 and pack taller tiles first. `repack(sizes)` preserves surviving indices, resets single padding to zero and emits `repacked(texture)` on success. Refresh sprite textures and regions and draw before sampling. Controls update automatically. `set_layout(index, fit, alignment := Vector2.ZERO, scale := 1)` uses 0–7 for fill, contain, cover, fit width, fit height, none, scale down and layout. Alignment axes range from −1 to 1. Layout scale ranges from 0.01 to 100. Drawing and pointer conversion share a transform.

`file.configure_pool(capacity, fixed := false)` keeps up to 0–16 idle surfaces (default 0). Fixed mode caps simultaneous leases and requires positive capacity. Repacking can briefly allocate a replacement before releasing the old surface. `pool_counts()` returns (leased, idle). The pool reuses exact dimensions, clears on reuse and dies with the file. Disable with `configure_pool(0)` to release idle targets.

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

Paths use Rive's `/` separator. `set_bool`, `set_number`, `fire` and `input_value` also take an optional final nested artboard path. `text_run(index, name, path := "")` and `set_text_run(index, name, text, path := "")` access named text runs directly.

`model(index, global_name := "")` returns a handle that keeps the file alive. `RiveModel.create(file, model_name, instance_name := "")` selects a default or named instance. `bind_model(index, model, global_name := "")` requires the same file. Handles provide `read`, `write`, `fire`, `nested(path)` and `replace(path, model_name, instance_name := "")`. Write image/font bytes or a bindable artboard name; read an artboard name or list length. Lists expose `item(path, index)`, `insert(path, index, model_name, instance_name := "")`, `remove(path, index)` and `swap_items(path, a, b)`.

`watch_property(index, path, enabled := true)` watches the actor's local model until reset or rebind. After simulation the plugin snapshots changes, then emits `property_changed(index, path, value)` after reported events. Closing in a listener does not cancel the remaining snapshot. `take_changes(path)` consumes the model handle's change flag; avoid polling a watched path on the same handle.

### Audio

Add [rive_audio.gd](example/addons/rive/rive_audio.gd) to the tree and call `attach(atlas)` before advancing. It uses the Godot mix rate and an 80 ms generator buffer. Set `stream_paused` to pause consumption and `detach()` before closing. For a custom sink use `enable_audio(rate)` (8–96 kHz), then `read_audio(frames)` (1–8192 stereo frames). Use one consumer per session. `play_audio(index, name)` starts a named audio event. These calls do not provide system audio focus or interruption handling.

### Events

`rive_event(index: int, name: String, properties: Dictionary, delay: float)` reports a Rive event with its number, string, boolean, and color custom properties and its raw delay in seconds.

`advance` copies pending reports before simulation and emits synchronously after simulation and any requested draw. An event raised during one `advance` therefore arrives on the next one. The host decides what to do with `delay`. The plugin never opens URLs.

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

The control centers the tile and preserves its aspect ratio. `hit_mode` selects `Hit.OPAQUE` (tile), `Hit.CONTENT` (Rive hit test), or `Hit.IGNORE`. It handles touch IDs, mouse hover and buttons, dragging, the wheel, pan gestures, and keyboard focus. It cancels unfinished gestures when the app loses focus or pauses and when the control is hidden or leaves the tree. It ignores Godot's emulated input events, so do not feed the same touch to Rive a second time as a mouse pointer.

When several controls share one atlas, the host still advances it once per frame. On pause, stop advancing, detach every control and close the atlas. On resume, reopen it and reattach the controls. Save any state you want to restore in the host, since reopening starts fresh.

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

[android/godot-4.8.patch](android/godot-4.8.patch) adds one native entry point to Godot 4.8, `rive_godot_vk_submit_v2`. The engine checks that the caller is on the render thread and that the queue is its main queue. It then submits the command buffer while holding that queue's `submit_mutex`, or waits for the queue to go idle when both the command buffer and the fence are null. When Godot maps background uploads or presentation to the same Vulkan queue as Rive, all three operations use that queue's lock.

The lock alone cannot preserve frame one. Rive ends each submission with a barrier to `SHADER_READ_ONLY_OPTIMAL`. After successful submission, v2 marks the atlas RID as sampled in Godot's render graph. Otherwise Godot could transition from `UNDEFINED` and discard that first frame. The bridge rejects a tracked usage other than initial or sampled. Keep the template and plugin together: neither the stock template nor v1 exports the required symbol.

[scripts/engine.sh](scripts/engine.sh) verifies the 4.8-stable source archive, builds with NDK 28.2.13676358 instead of upstream's default NDK 29, and produces the ARM64 `template_release` library with AccessKit and Swappy disabled. The patch also makes the engine request `VK_KHR_shader_float_controls` when the device offers it. The sample replaces only the JNI libraries in the official AAR and keeps its Java host. A product that depends on AccessKit or Swappy has to integrate them separately and retest.

## Metal texture ownership

Godot 4.8 defaults to untracked Metal heaps and inserts fences for work its graph can see. Rive submits outside that graph. The plugin therefore allocates a private texture with native hazard tracking on Godot's device and imports it via `texture_create_from_extension`. Godot retains the texture and declares imported resources to its encoders. Rive commits on Godot's queue, waits before reusing each of three slots, and drains its pending buffers on close. This requires no global synchronization setting or modified iOS template.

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

The check covers 13 methods on `RenderingServer`, `RenderingDevice`, `RDTextureFormat`, and `Texture2DRD`, including `texture_create_from_extension`, and 16 enum values. Their hashes and values match. The plugin declares 4.8 as its minimum version.

## What is not supported

This is not a promise of compatibility with everything the Rive editor can author. Missing today:

- The system soft keyboard and IME composition
- An accessibility tree
- Dedicated host interfaces for scripting
- More than one artboard and state machine per atlas
- Automatic DPI and camera visibility policies

The rating demo resumed on the OPPO. Native host recreation, iOS suspend and resume, device loss, long-term memory trends, other GPUs, desktop and simulator rendering remain unverified. See [VALIDATION.md](VALIDATION.md).

## Before you ship

The [MIT license](LICENSE) covers the plugin source. It does not grant rights to third-party runtime binaries or sample artwork. We recommend keeping the assembled sample for internal testing until you clear those rights. Keep application logic and simple UI in the host. Use an atlas only where independent Rive animation or interaction is needed, and stop drawing when the stage is inactive.

`open` and the first `advance` can each block for more than a second on the tested OPPO. Prepare the scene before the interactive transition. Each atlas owns a render context and its own frame completion sequence. Sharing a context across atlases would require a common completion timeline. See [measurements](PERFORMANCE.md).

Before a binary release, test lock and unlock, native host recreation, device loss and recovery, and additional Vulkan GPUs. The bridge queries physical device features, which alone does not prove what Godot enabled on the logical device. Confirm the selected Rive rendering path and test both MSAA and non-MSAA paths; a pass on one Adreno does not establish either path on other GPUs.

### Test hooks and build output

`live_counts()`, `footprint_kib()`, `source_hash()`, and the Metal queue log line exist in the acceptance and benchmark builds. A standalone `scripts/plugin.sh` build and the rating sample do not contain them.

### ABI match with the prebuilt Rive library is only partly proven

The plugin compiles against Rive Runtime headers and links the prebuilt library from the rive-unity package `0.5.3-canary.326`. The [`.rive_head` in rive-unity](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/.rive_head) and the [`.rive_head` in rive-runtime](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/.rive_head) both read `2366806afac27823232c8f638df632142aea2565`. The commit IDs of the two public repositories cannot be compared directly.

Every build checks both markers, the library digests, the Runtime source checkout, and the presence of text, layout, Luau, and external-audio symbols on both platforms. `Artboard::audioEngine()` corresponds to `EXTERNAL_RIVE_AUDIO_ENGINE`, which affects `m_audioEngine`. `File::makeScriptingVM()` corresponds to `WITH_RIVE_SCRIPTING_LUAU`, which affects `m_scriptedInterpolatorsInitialized`. The remaining audio macros follow `premake5_v2.lua` from the same revision.

The bridge also checks four ARM64 allocation sizes against both pinned libraries at compile time. `ArtboardInstance` takes 1184 bytes, `StateMachineInstance` 352, and `ViewModelInstanceRuntime` and `RiveRenderer` 96 each. Recheck the allocation sites when updating either binary. Removing `EXTERNAL_RIVE_AUDIO_ENGINE` reduced the artboard to 1176 bytes and failed the iOS build as intended. Removing `WITH_RIVE_LAYOUT` left the sizes unchanged. These checks cannot prove field offsets, virtual method order or inline definitions. Full ABI verification still needs the upstream build manifest or a build from matching source.

Two additional sizes were checked offline, outside the four assertions. In the device archive, `File::import` passes 704 to `operator new` (`file.o`, relocation `0x8c4`), and `RenderContextMetalImpl::MakeContext` passes 1344 (`render_context_metal_impl.o`, `0x40`). The Android allocation sites match. The four assertions alone miss changes in `WITH_RIVE_SCRIPTING_LUAU`, `DEBUG` and `RIVE_CANVAS` that affect these two types.

### Android has two C++ runtime providers

Unity's `librive.so` embeds an NDK r27 C++ runtime. The bridge uses NDK 28.2 headers and also links `libc++_shared.so`. Both libraries export all 34 of the bridge's imports from the shared runtime, including allocation, exception and mutex functions. The external loader added string assignment and multiple-inheritance RTTI to the checked set. `librive.so` appears first in `DT_NEEDED`, so it may satisfy those imports. Static inspection cannot establish which definitions a running process actually uses.

[check-link.sh](scripts/check-link.sh) checks that relative order and pins the sorted set of imports shared with the template's libc++. The Unity library itself is pinned by digest. If either check fails, inspect the two symbol tables again before updating the pins. Passing does not establish ABI compatibility.

### Third-party notices are incomplete

The notice bundle includes the Skia BSD text, MoltenVK v1.4.2 license and Vulkan Memory Allocator v3.3.0 license. These are reference texts. Check the actual MoltenVK dependencies and the allocator inside the prebuilt Android library before distributing binaries. Godot's copy of the allocator cannot establish which version Rive linked.

All samples bundle `THIRD_PARTY_NOTICES.txt`. Include the copy from `build/android/` or `build/ios/` in your app. It contains this project's MIT license, the four top-level licenses below, Godot's `COPYRIGHT.txt`, the Independent JPEG Group acknowledgment and [15 pinned texts](scripts/notices.sha256) covering the references above plus HarfBuzz, libhydrogen, JPEG, PNG, WebP, Luau and Lua, miniaudio, SheenBidi, Yoga and zlib.

The references come from the Runtime dependency scripts. The iOS archive also records dependency paths for eight of these components. Its libpng path names the moving `libpng16` branch, and both binaries identify the library as `1.6.60.git`. The manifest pins the license text, not the exact libpng source that Unity compiled. Check the complete dependency inventory and any additional notices against upstream build records before distribution.

The top-level licenses of [Godot](https://github.com/godotengine/godot/blob/4.8-stable/LICENSE.txt), [godot-cpp](https://github.com/godotengine/godot-cpp/blob/e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77/LICENSE.md), [Rive Runtime](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/LICENSE), and [Rive Unity](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/LICENSE) are all MIT. Before release you still have to keep the copyright and license texts, check which terms apply to distributing the Unity prebuilt library outside Unity, and review its embedded dependencies and the third-party notices of the Godot template.

### The sample assets are not cleared for redistribution

- `rating.riv` comes from the rive-flutter example linked above.
- The media probes use `sound.riv`, `component_list_1.riv`, `global_viewmodels_test.riv`, `runtime_nested_inputs.riv` and `out_of_band/` from the pinned Rive Runtime tests.
- `jellyfish_test.riv`, `click_event.riv`, `light_switch.riv`, `drag_event.riv`, `car_widgets_v01.riv` and `data_viz_demo.riv` come from `tests/unit_tests/assets/` in Rive Runtime.

None of them has a separate redistribution grant, and the right to redistribute the jellyfish artwork and its embedded assets on their own is unconfirmed. They are for local testing only. Replace them with your own assets or obtain permission before any public release, and do not ship this repository's acceptance package or sample assets with a product.

### Source license

The original plugin, patches and examples are [MIT licensed](LICENSE). Godot retains its own MIT copyright. The bundled Gradle wrapper is Apache-2.0; see its [license](android/gradle/wrapper/LICENSE) and [notice](android/gradle/wrapper/NOTICE). This repository does not grant rights to third-party binaries or artwork downloaded separately.
