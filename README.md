# Rive Atlas for Godot 4.8

Use interactive [Rive](https://rive.app) animations as Godot controls or sprites on Android and iOS. [Share one loaded file](GUIDE.md#share-a-file-across-sessions) across screens and render up to 16 independent state machines per GPU texture. The host controls file lifetime and supplies any external media.

[Integration guide](GUIDE.md#use-it-in-your-own-project) · [API reference](GUIDE.md#api-reference) · [Device tests](VALIDATION.md) · [Benchmarks](PERFORMANCE.md)

## Try the five-star rating demo

Tap a star. Rive handles the hit test and animation, then sends a `Star` event to Godot. The [sample scene](example/rating.gd) uses its `rating` value to update a label.

Build on an Apple silicon Mac for an ARM64 phone using Godot’s Mobile renderer. No Unity editor is required. Desktop, editor, and simulator builds are unavailable.

| Target | Renderer | Godot export template |
|---|---|---|
| Android | Vulkan | **[Patched template required](GUIDE.md#the-android-template-patch)** for safe queue sharing |
| iOS 18+ | Metal | Official 4.8-stable template |

[Install the tools and fetch the dependencies](GUIDE.md#run-the-rating-example), then build for one platform from the repository root:

```bash
# Android
bash scripts/engine.sh  # First build or after a template patch change
RIVE_SAMPLE=rating bash scripts/android.sh
```

```bash
# iOS: export PROFILE and IDENTITY for development signing first
RIVE_SAMPLE=rating bash scripts/ios.sh
```

[Install and launch on Android](GUIDE.md#android) · [Install and launch on iOS](GUIDE.md#ios)

## Control sprites independently

In the [jellyfish example](example/school.gd), three sprites share a texture. To activate only the first jellyfish, pass its index to `set_bool`:

```gdscript
atlas.set_bool(0, "BodyisHover", true)
```

See [how to load, animate, and release the atlas](GUIDE.md#display-an-atlas-tile-with-sprite2d).

## Project status

Experimental [MIT](LICENSE) source preview. The OPPO PGAM10 passed the current device suite. The iPhone 16 passed on an older native revision; the current Metal build installed but could not launch while locked. No runtime binaries or Rive artwork are distributed here. The Gradle wrapper has its own [license](android/gradle/wrapper/LICENSE) and [notice](android/gradle/wrapper/NOTICE). Review the [ABI and redistribution limits](GUIDE.md#before-you-ship) before shipping.

Run the [host checks](tests/run.sh) with `bash tests/run.sh` and Godot 4.8 on `PATH` (or set `GODOT` to its executable). CI exercises input and recovery with a stand-in atlas, not the native renderer. Run the [device benchmark](PERFORMANCE.md#repeat-the-five-step-benchmark) separately. When reporting a rendering problem, include the plugin commit, engine version, GPU, OS and renderer. Remove device identifiers and signing details from logs.
