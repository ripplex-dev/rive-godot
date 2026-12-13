# Device validation record

This file records what was run on real devices, what passed, and what was never tested. See the [integration guide](GUIDE.md) for build instructions and [PERFORMANCE.md](PERFORMANCE.md) for frame rates and load times.

Device results come from the standalone sample `dev.riveatlas.sample` on two phones. No Godot editor was installed on a device, no production app was touched, and nothing was published.

| Device | OS | GPU and API | Device variable |
|---|---|---|---|
| OPPO PGAM10 | Android 14 | Adreno 644, Vulkan 1.1.128 | `ANDROID_SERIAL` |
| iPhone 16 | iOS 27.2.1 | Metal | `IOS_UDID` |

## How to read this record

A revision is named by the first eight hex digits of the SHA-256 of `src/atlas.cpp`. The latest revision tested on both devices was **a9be911a**. Use the matching C++ and `stage.gd` revisions when verifying historical reports.

Each run is identified by its process ID and by an evidence directory under the local `build/` tree. That tree is ignored by Git, so the raw logs, screenshots, and signed packages exist only on the machine that produced them.

| Revision | Android (OPPO) | iOS (iPhone 16) |
|---|---|---|
| **583ffe4f** | Shared file, scheduling, layout and media probes plus 50 rounds each with and without Vulkan validation. | Signed, verified and installed. Launch denied while locked. |
| **2dd1a529** | 50 rounds each with and without Vulkan validation, including the long-press regression. | Signed and verified only. Device locked. |
| **a9be911a** | Vulkan v2 passed 50 rounds each with and without validation, including concurrent uploads. | 50 rounds each with and without Metal API Validation, including synthetic concurrent input. |
| 4e84ec3c | APK built and signature verified. OPPO disconnected. | Signed sample installed. Device locked before launch. |
| fd64bbaa | 50 rounds pass on the patched template with Vulkan validation layers and concurrent uploads. The rating sample returns the tapped ratings. No 50-round run of the final package without the layers. | 50 rounds pass with and without Metal API Validation. The validation run used the previous `stage.gd`. The new rating package was not touch-tested. |
| 693956e7 | 50 rounds pass with and without validation layers. Gesture cancellation verified. Rating taps verified. | 50 rounds pass in three launches. Rating verified with synthetic touches only. |
| 452f8058 | Interactive API probes and 50 rounds pass with and without validation layers. Rating verified with `adb` taps. | Built and signature-checked only. The phone was locked. |
| 5bb45bc8 | Boolean-only version on the official template. 50 rounds pass in four launches. | 50 rounds pass in three launches. |

## 583ffe4f: shared files, scheduling, targets and media

Stage `6b669fcf`, OPPO PGAM10. Both runs passed the report, pixel and memory gates. All six output PNGs matched byte for byte across the two runs. Every round ended at zero live sessions and contexts. The Vulkan log confirms the Khronos layer loaded and contains no VUID or validation error. Both logs include the known missing `project.binary` fallback to `project.godot`.

| Local evidence | PID | Native heap KiB, round 5 to 50 | Graphics KiB, round 5 to 50 |
|---|---:|---:|---:|
| `build/parity/v1` (validation) | 9045 | 214424 → 214164 | 15308 → 15308 |
| `build/parity/plain` | 11719 | 149032 → 148060 | 15312 → 15312 |

The probes run once before the loop. The loop stresses the original private import path. The [separate handoff benchmark](PERFORMANCE.md#holding-the-file-removed-repeat-imports-on-oppo) exercises repeated retained visits.

- P0: a failed import followed by retry, overlapping owners with two alternating targets and independent inputs, survivor after close, disjoint owners and version separation.
- P1: 90 hidden ticks with no draw, one draw on reappearance, ten idle ticks without a draw and one forced draw. Host tests also exercise registry mutation during dispatch.
- P2: a fixed one-slot pool, denied overflow, matching RID reuse, invalid repack, growth and shrink, updated control regions, preserved input and eight fit modes. This does not provide pixel goldens for every layout or pooled clear.
- P3: missing and supplied external PNGs, nested boolean input, global color binding, list insertion, edit, swap, removal and unsubscribe, nonzero stereo samples from `sound.riv` and a low-volume Godot generator smoke test. No speaker listening test, external font/audio fixture, binding image/font/artboard swap, direct text-run or nested model replacement verification yet.

All three APKs passed signature and 16 KiB alignment checks. Both iOS libraries linked (device and simulator); the device app passed deep signature verification. The phone required its passcode. There is no Metal execution result for this revision.

## What the acceptance sample checks

The default sample, [example/stage.gd](example/stage.gd), is the acceptance test. This is what the current script does. The history sections note which parts existed at the time.

**Report header.** The first line of `atlas.txt` records the OS, the engine version string, the rendering driver, the SHA-256 of the C++ source compiled into the plugin, the SHA-256 of the packaged `stage.gd`, and the process ID.

**Interactive API checks**, once per launch:

- `click_event.riv`, two instances opened by artboard and state machine name. A press, a cancel, and a late release produce no event. The control must cancel on hide, removal, focus loss, pause, system cancellation and `control.reset_actor()`. Each time the late release is rejected, and a normal tap afterwards fires exactly once on the second instance.
- Two overlapping synthetic touches go through `Viewport.push_input()` to differently sized controls. Cancelling the left contact must leave one click on the right. Reusing both IDs without cancellation must yield one click on each instance.
- `rating.riv`, two 256-pixel instances opened by name. Opening a missing artboard and a tile size of 63 are rejected. One instance has its `rating` input set to 2; the other has its fourth star pressed and released. The events received must be exactly `[0, Star, 2]` and `[1, Star, 4]`.
- `light_switch.riv`, two instances. Both switches are turned off, only the second is reset, and the inputs read off and on.
- `drag_event.riv`, two instances. Writing the view model property `isClicked` on the first leaves the second unchanged, and a missing path is rejected. The second instance then receives a press, two moves, and a cancel.

**50 create and destroy rounds** in one Godot process. Each round:

1. A probe object rejects a count of 0, a count of 17, and four bytes of garbage. It then opens one actor, rejects a second `open`, submits one frame, and drops its last reference. The RD texture must become invalid and the live counts must return to zero.
2. A `School` subtree opens three independent instances in a 1032×1032 atlas. Out-of-range and missing inputs must return `false`.
3. On Android only, a worker thread creates 32 storage buffers of 256 KiB each with initial data while the render thread advances the atlas. The main thread waits for the worker, reads back the first bytes of each buffer, checks the sequence number, and frees it.
4. The atlas advances 96 frames at 1/60 second. Frame 20 turns the left jellyfish on, frame 44 switches to the right one, and frame 68 turns everything off. At frames 15, 39, 63, and 91 the script reads the playing animation names, scores `BodyisOn` as 1 and `BodyisOff` as 0, requires exactly one of the two per actor, and expects `000`, `100`, `001`, `000`.
5. The subtree is removed and closed twice. The texture size must drop to zero, the old RID must be gone from the rendering device, a further `advance` must be refused, and the session and context counts must go from 1/1 back to 0/0. Godot 4.8's `Texture2DRD` still returns the old RID number after it is detached, so ownership is judged with `RenderingDevice.texture_is_valid`.

**Sampling in rounds 5 and 50.** Both rounds take the same five viewport screenshots (frames 0, 15, 39, 63, 91) and one readback of the raw atlas. The readback happens only after the last draw, because it can change the image layout, and the atlas is closed right after. Once the session is closed, the script leaves a window for a memory snapshot. The two snapshots from the same process are compared against a preset growth budget: 16 MiB each for Android Native Heap and Graphics, 32 MiB for iOS `phys_footprint`.

**After round 50** a 51st subtree stays on screen. Tapping the left, middle, or right of the screen toggles that jellyfish.

Limits of this test:

- The live counts track only objects the bridge holds directly.
- A difference between two points is not a peak, a long-term trend, or proof of zero leaks.
- The script never releases an object on a background thread on purpose. That error branch leaks by design.
- Loss of focus and system cancel are synthetic events. A real OS interruption was not tested.
- Concurrent uploads were not compared with the old unlocked submit path. A passing stress run cannot establish that the test would detect a missing lock.

### What the offline checks add

`scripts/check.sh` pulls the report and images from the sample's container and runs two scripts.

`scripts/report.py` compares the header with the SHA-256 of the local `src/atlas.cpp` and `example/stage.gd` and with the PID of the running process, replays the expected record sequence for all 50 rounds, and applies the growth budget. On Android it expects the engine version string of a custom build, so a package built on the official template fails the check.

`scripts/pixels.py` checks the raw atlas: all three tiles are non-empty, and the 2-pixel margins and the unused fourth tile are fully transparent. In each screenshot it crops a 260×278 region around each sprite, starting at (−130, −153) from the sprite center, and requires all three sprites to be visible. It then compares the left and right sprites with the middle one, using the sum of absolute RGB differences per pixel, averaged over the region. Frame 15 must show three matching poses, frame 39 only the left sprite changed, and frame 63 the right sprite changed. Returning to off does not rewind the animation, so frame 91 is not required to show three identical sprites.

Negative tests confirmed that the checks reject a wrong PID, an empty atlas, non-transparent margins, swapped left and right sprites, and frame 15 passed off as frame 39.

## 2dd1a529: source preview

Local evidence: `build/preview/`. The stage was `a2440200` and the control was `836815c6`. Both OPPO runs passed the report and pixel checks. All six PNGs matched byte for byte. The validation log confirmed Core Checks and Thread Safety with no Vulkan validation errors. The private validation settings were removed.

| Run | PID | Native Heap, rounds 5 → 50 (KiB) | Graphics (KiB) |
|---|---:|---:|---:|
| `regular/` | 9105 | 151304 → 149088 | 15308 → 15308 |
| `vvl/` | 10214 | 215796 → 213804 | 15312 → 15312 |

Both standalone plugins built. The four Android packages passed signature and 16 KiB alignment checks. The iOS stage and rating apps passed deep signature checks. The simulator plugin linked. The new per-draw Metal autorelease pool has not been exercised on a phone. `bash tests/run.sh` checks overlapping mouse buttons, long press, pause, resume and bounded retry with a stand-in atlas in headless Godot 4.8. It does not simulate GPU failure or physical fingers.

The OPPO rating sample (`45632238`, PID 12423) survived three consecutive trips to Home and back in the same process. After each resume, an ADB tap returned the expected `Star` value: 2, 4, then 5 (`resume*.log`). This checks foreground recovery, not lock screen or device loss. The ordinary stage APK was restored after testing.

## a9be911a: tracked Metal texture and Vulkan v2

Local evidence: `build/atlas-v2/`. These are SHA-256 digests, not commit IDs.

```text
a9be911a47ab0950f178ab13ff44931fe28996f9a0e4c99ae33500758f3fbeac  src/atlas.cpp
7b8ac10e9a60d899328d0e2a10a08887195bef67e8f94ad90a03caaf3ca5565b  example/stage.gd
efcd51123767ab44efc75c4f0d787ce39429a5b585d16e00ac54a9dd2c03468f  example/rating.gd
1e7e0bf30dde01696b93bdfb1877f518ee74dc03584369b33db312e44a61f915  android/godot-4.8.patch
381204531a4127f892962e641258ebbfb74b4f2ab03799efee5ba2d52029aeaf  godot.aar
76bf878b7b1a7d8b0ed24138ede6667525f73f430d3f714bb40cc0991c10e3db  stage.apk
4973b2e1ec38379de3a02042481f358965e332609583bf356c5b0827cac29aa2  vvl.apk
983743eb762fb28ffee244e23bc2d79ceebde4e938e716baab8351f91f181abf  rating.apk
38a4ec10c764f983a9e6c6f6a326c691040f82c7d4721560b8c7ffd27dfa3dfe  stage/Atlas.app/Atlas.pck
```

| iPhone evidence | PID | Round 5 → 50 footprint (KiB) | Checks |
|---|---:|---:|---|
| `ios1/` | 22575 | 400050 → 387586 | Report and pixels passed |
| `metal/` | 22588 | 399938 → 413970 | Report and pixels passed, `MTLDebugCommandQueue` confirmed |

Both runs passed the cancellation and two-control overlap checks. The raw atlas and frames 15, 39, 63 and 91 matched byte for byte. Frame 0 differed but all three actors were visible in both captures. The validation log contains 50 expected invalid-file messages and one unresolved `NSMapGet` null-table warning. No Metal validation error appeared. The validation process was terminated after capture for a relaunch. One earlier relaunch failed to return a PID; the last ordinary launch was not collected. No second ordinary pass, sustained performance result or physical multi-touch claim follows from these runs.

Offline replay of these historical reports requires the archived APK and evidence directories on the original test machine. Use the native source at `f783edd` and extract the exact stage from the archived APK. The current stage includes additional tests and must fail the old report's digest check. For fresh runs use [Reproduce](#reproduce).

```bash
set -e
root=$PWD
snapshot=$(mktemp -d)
mkdir "$snapshot/src" "$snapshot/example"
git show f783edd:src/atlas.cpp > "$snapshot/src/atlas.cpp"
unzip -p build/atlas-v2/stage.apk assets/stage.gd > "$snapshot/example/stage.gd"
for run in ios1:22575 metal:22588; do
  dir="$root/build/atlas-v2/${run%:*}"
  (cd "$snapshot" && python3 "$root/scripts/report.py" ios "$dir" "${run#*:}")
  python3 scripts/pixels.py "$dir"
done
rm -r "$snapshot"
```

The Android engine exports `rive_godot_vk_submit_v2`. The standalone plugin and all three APK bridges import it. The AAR has only `libgodot_android.so` and `libc++_shared.so` under `jni/arm64-v8a/`. All three APKs passed `apksigner verify` and `zipalign -c -P 16 4`. Only `vvl.apk` bundles the validation layer. Both iOS packages passed deep signature checks. Only acceptance builds contain the three diagnostic methods. The iOS Simulator plugin linked, but the [Godot simulator limitation](GUIDE.md#simulator-link-check) prevented running the sample.

| OPPO evidence | PID | Native Heap, rounds 5 → 50 (KiB) | Graphics (KiB) |
|---|---:|---:|---:|
| `oppo-dec13/regular/` (`stage.apk`) | 27721 | 146884 → 144744 | 15308 → 15308 |
| `oppo-dec13/vvl/` (`vvl.apk`) | 28752 | 217256 → 214112 | 15308 → 15308 |

Both runs passed 50 rounds and reopened the interactive stage. All six PNGs matched byte for byte across runs. The ordinary run's pixel check was replayed with Pillow 13.0.0 because the system Python lacked Pillow. The validation log confirmed Khronos Core Checks and Thread Safety with no Vulkan validation errors. The private settings file was removed and the ordinary APK restored. These runs did not measure sustained frame rates or physical multi-touch.

`python3 scripts/touches.py FILE PID` checks a saved `rating.txt` against the packaged script digest and process. It expects star 1 held until its event, then star 5 pressed while 1 is held, both released after the second event, then separate presses and releases on 2 and 4. A synthetic trace passed and seven malformed traces failed. This is a parser check, not evidence of real fingers or simultaneous hits on one Rive control.

### Android long-press regression (same native library)

On the OPPO, holding the first star for 1.45 seconds with `adb shell input swipe` at a fixed point produced two presses for contact 0. Godot marked the second press and the release with `long_press`. A probe at the Rive call site observed two downs before the fix and one down plus one release afterwards. A subsequent tap on star 4 still worked. The rating sample records contact transitions, not the extra gesture notification. The strict two-finger checker is unchanged. This single-contact probe does not verify a physical two-finger run.

The stage now sends a late long press after hiding and restoring the control, then checks that a fresh press with a long-press release clicks once. The old control emitted an unexpected click after hiding. With `rive_control.gd` `44716518` and `stage.gd` `a2440200`, the ordinary run passed 50 rounds (PID 3074, `oppo-dec13/hold/regression/`). Use the original `7b8ac10e` stage for the earlier reports above.

### Physical two-finger rating on both phones

On the OPPO and iPhone 16, the operator held star 1 and pressed star 5 with a second finger on the same control, released both, then tapped 2 and 4 separately. The unchanged checker passed on both with `(rating, active contacts)` of `(1, 1), (5, 2), (2, 1), (4, 1)`. Each rating fired once and no contacts remained down. The first two rating events were 2.766 seconds apart on the OPPO. The iPhone trace records order only.

Both used `rating.gd` `d19d644d` and `rive_control.gd` `44716518`. Local evidence:

- OPPO: `oppo-dec13/hold/rating-5688.nArf56`, PID 5688, `final.apk` SHA-256 `4c0510d5ccb8acbc751256676136fede2cc5c640960b101f25d32c430d7006e7`.
- iPhone 16: `iphone-dec13/rating/trace-1797150756.txt`, PID 23552, `Atlas.pck` SHA-256 `fcb5baacbd37c1e1bd82317c73e9af380aef50b601dc722087ecf93cf19850e9`.

## 4e84ec3c: build isolation and concurrent touch regression

`src/atlas.cpp` adds compile-time size checks only. The new `stage.gd` digest starts with `7b8ac10e`. Local build logs are in `build/abi/`. Both standalone builds and both acceptance builds passed. The standalone library hashes stayed unchanged after packaging the samples. Only the acceptance libraries contained the diagnostic method names. The AAR contained exactly the two ARM64 JNI libraries from the patched engine build. `apksigner verify`, `zipalign -c -P 16 4` and `codesign --verify --deep --strict` passed. Both packages contained the same notices, including all 12 additional files.

The headless routing probe used a stand-in for the native atlas. Its script and log were not retained. Use the later `a9be911a` two-control test for reproducible evidence of synthetic input routing. Neither test covers two fingers on a single control.

## fd64bbaa: shared Vulkan submit lock and ABI build flags

Local evidence is in `build/locked/`.

```text
fd64bbaaa5be78aeef35785bf91c60382ffd74494aa135139a77333fdc6d31ff  src/atlas.cpp
06cc2ef54d9d3496d65824c0bed3bc67c84a56760b8dbee63ef5369260360be2  example/stage.gd
3dcf90e114c88c0489bd64757c8495373028babdd0b17746b2ba759c25440ecd  android/godot-4.8.patch
d76a8c16173b25c9dfee4798ff4fe100bb49b70817a21947994126f3f430a70f  patched libgodot_android.so in the APK
da431ed854d6d61ca821ea5c4a44a5f3e813949d6255e02069b82dd018cec6a1  acceptance libriveatlas.so in the APK
ae43a2d28fc622f32327465e94968baf53594c64299d5709d7bc997d0a6f58ce  rating libriveatlas.so in the APK
```

### Android: concurrent uploads pass under the validation layers

After `bash scripts/engine.sh`, the runs used the validation-layer setup from [Reproduce](#reproduce) and `scripts/record_android.py`. This revision added the concurrent upload step. Over 50 rounds it makes 1,600 uploads, 400 MiB in total.

Scheduling cannot guarantee that two submissions overlap exactly. The synchronization claim rests on the code path: the engine's real queue is guarded by one `submit_mutex`. The NDK's `llvm-nm -D` confirms that the plugin imports `rive_godot_vk_submit_v1` and imports neither `vkQueueSubmit` nor `vkQueueWaitIdle`. Reapplying the final patch to the six original files gives source that is byte-identical to what was built.

**First patched template**, PID 5634, evidence `vvl/`. 50 rounds pass. The `VK_KHR_spirv_1_4` dependency error was still reported, so the template was then changed to also request `VK_KHR_shader_float_controls`. The build does not enable Swappy, so the disappearance of the old template's presentation semaphore error cannot be credited to the shared lock.

**Final template**, PID 7683, evidence `verified/`, package `notices.apk`. 50 rounds pass.

| Metric | Round 5 | Round 50 |
|---|---:|---:|
| Native Heap (KiB) | 214944 | 213712 |
| Graphics (KiB) | 15312 | 15312 |

The log confirms that the Khronos validation layer, Core Checks, and Thread Safety were loaded, and it shows no Vulkan validation error. The six PNG files are byte-identical to those from the first template. Startup still prints that `project.binary` was not found; the host then reads the text `project.godot`. The sample's private `vk_layer_settings.txt` was deleted afterwards.

The final package was not run for 50 rounds without the validation layers. Performance without the layers is in [PERFORMANCE.md](PERFORMANCE.md).

### Android: the rating sample returns each tapped rating once

The rating package without diagnostics, PID 10136, evidence `stars/`, on a 2400×1080 landscape screen, driven with `adb -s "$ANDROID_SERIAL" shell input tap X 530`.

Taps on a blank area and at the left-edge coordinates estimated by centering on the full screen (898, 1502, 1049, 1351) triggered nothing. Taps on the star centers measured from a real screenshot (952, 1556, 1103, 1405) each returned exactly one `Star` event, with ratings 1, 5, 2, and 4. The initial, blank, and four rated screenshots are identical to those in `build/cancel/official`.

### iOS: 50 rounds pass with and without Metal API Validation

**Metal API Validation**, PID 22193, evidence `ios/`. The phone locked partway through. After it was unlocked, the same process finished all 50 rounds. Footprint went from 393810 to 397474 KiB, with no Metal validation error. This package predates the Android upload step and contains the `4fb267f0` version of `stage.gd`; it was checked against a snapshot of that script. Its last five images match the 693956e7 validation-layer result. The signal 9 at the end of the console log is the rating sample being installed over it.

**Final ordinary package**, PID 22238, evidence `ordinary/`. 50 rounds pass. Footprint went from 410082 to 406978 KiB, and the six images match the ordinary 693956e7 run. After `PASS` the log also contains `tap 2 true`; the source of that input was not recorded.

The phone was then switched back to the rating sample without diagnostics, PID 22249. Finger taps were not verified on this new iOS rating package.

### Notices

`THIRD_PARTY_NOTICES.txt` is byte-identical in the iOS app and the Android APK, with digest `194581ba…`.

## 693956e7: fixes after review

```text
693956e72f5e1300af82b5b9712f1621f19f297aedb4e7597bf4b8c2da2f3a58  src/atlas.cpp
4fb267f0c906442a4f88022e126b96c4d7a0cd5021c37b87169acb5fe0f79ad0  example/stage.gd
8493fe344d94e6614160070a4926864feeac6ac00d20d05e950b285cc7db1057  example/addons/rive/rive_control.gd
a9af1c7860fff2832ab3dc2c0c7b7898a6082e80774990bde3d07df54b3a47f8  acceptance libriveatlas.so in the APK
b3a5addf1b2eec6ac6b8e7d08b907099eafad8de216e0c1085370ca06f081b9a  rating libriveatlas.so in the APK
```

### Android: 50 rounds pass with and without validation layers

The ordinary run, PID 31516, and the Vulkan validation run, PID 548, each pass 50 rounds. Reports, screenshots, and `check.log` are in `build/cancel/{regular,vvl}`.

| Run | Native Heap, round 5 to 50 (KiB) | Graphics, round 5 to 50 (KiB) |
|---|---:|---:|
| Ordinary | −3428 | +4 |
| Validation layers | −1492 | +4 |

The six PNG files are identical across the two runs. The validation layers reported only two errors, the extension dependency and the presentation semaphore, both of which an empty host on the old template also reproduces (see [the 5bb45bc8 control run](#android-graphics-growth-fell-from-4168-to-4-kib-with-symmetric-sampling)).

The validation settings were then removed and the rating package without diagnostics was reinstalled, PID 1585. Its six screenshots under `build/cancel/official` match the review baseline, and touches returned exactly 1, 5, 2, 4. The older `build/input/{ui,vvl}/check.log` files were recomputed offline from the matching source snapshot.

### Cancel does not undo an action Rive already took

`rating.riv` writes `rating = 4` on pointer down. Cancelling right away still delivers a `Star` event (OPPO PID 31197, `build/cancel/no_up`). A cancel cannot take back an action that has already run. If a button must let the user slide away to cancel, use a click listener inside the Rive file.

The default sample therefore switched to the Runtime's `click_event.riv` to test cancellation, with the checks described under [What the acceptance sample checks](#what-the-acceptance-sample-checks). For comparison, leaving out the cancel at the same coordinates produces one click. On the device the touches were injected inside Godot.

A separate probe with the same library cleared the host's last reference inside the first rating callback. Both events were still delivered and the counts were zero on the next frame. The omitted-cancel and release probes are in PID 32462, `build/cancel/probe-console.log`. That probe, the older `build/inputs-extra`, and the performance experiments exist only as local files and are not in Git. The [integration guide](GUIDE.md) explains how to rebuild the default cancel regression and the rating sample from source.

### iOS: three launches pass, and the two ordinary runs produce identical images

The default package `build/Atlas.app` passed 50 rounds in each of three launches on the iPhone 16. No footprint exceeded the 32 MiB growth budget.

| Launch | PID | Footprint, round 5 to 50 (KiB) |
|---|---:|---|
| Metal API Validation | 22109 | 419634 → 397250 |
| Ordinary | 22111 | 386898 → 408178 |
| Ordinary | 22112 | 389090 → 389954 |

The six images from the two ordinary runs are byte-identical. In the validation run, about 4.51% of the pixels in the first image differ, by at most 2/255 per channel; the other five images are the same. The validation log shows no Metal API error.

The local script `bash build/cancel/run-ios.sh` starts from the already launched validation process and runs `bash scripts/check.sh ios "$IOS_UDID" build/cancel/iosN` for N = 1, 2, 3. Each directory keeps the report, console log, PNG files, and check log.

### iOS: the rating sample was verified with synthetic touches only

After the stress test, the local script `bash build/cancel/verify-ios.sh stars` ran as PID 22124. Its test script extends `rating.gd` and sends synthetic touches through `Viewport.push_input`. A tap on a blank area produces no event. Taps on stars 1, 5, 2, and 4 each return exactly one `Star` with the matching value, and the Godot label follows. Results are in `build/cancel/stars/results`.

The path from a finger through the iOS input system was not verified. Finally `bash build/cancel/verify-ios.sh official` installed and launched the rating package without diagnostics, `build/cancel/official/Atlas.app`, PID 22127.

### Open ABI risks at this revision

The iOS static link can merge inline definitions that share a name. Building as C++17 fixes only the known case of string default values. Among event custom properties, only numbers were verified; reading strings, booleans, and colors was not, and neither were enum bindings. These paths depend on the headers and the library agreeing on layout.

## 452f8058: review baseline, Android passing, iOS built and signature-checked only

Compiler flags affect behavior, so a matching C++ source digest alone does not show that two binaries are the same.

```text
452f80584e434b14c7e0389d285d2e1e794547a8d61328898f96f02b1c112aa9  src/atlas.cpp
56230e2d50dc6471c4ee808c1c6e587f0eaa81a46430fdecf6ff918a42bc8485  example/stage.gd
4a748f9ebcb60b8804796eb6a723f443478598efe66365ac7914a0b0d90d203c  example/addons/rive/rive_control.gd
377fd233ac667fef97105f820f1134afb08a66569e66653e33e0129a20023023  acceptance libriveatlas.so in the APK
daeb0519ae99bdf61895e511da5642ac2269e3a055749ad297a6ca3165aed2b3  rating libriveatlas.so in the APK (no diagnostics)
```

### A symbol clash crashed name lookups until the plugin stopped exporting Rive symbols

The OPPO first crashed when looking up an artboard name that does not exist; see `build/input/final1/crash.log`. Inside `File::artboard`, the Unity library initializes `ComponentBase::name()::defaultValue`, and the address it wrote to belonged to a read-only weak symbol of the same name exported by the plugin. After a linker export map was added on Android, the same lookup no longer crashes. The build now enforces that the plugin exports only `rive_atlas_init`.

The iOS static link showed a related problem: the default value sat in `__TEXT,__const` with a separate initialization guard. After the switch to C++17, `nm -m ... | c++filt` shows both in `__DATA,__data`. This check does not prove that the whole ABI matches.

### Android: interactive probes and 50 rounds pass

**Default sample**, PID 25555, `build/input/ui/`. Before the create and destroy rounds, the default scene ran three official files:

- `rating.riv`, two 256-pixel instances of one atlas opened by name. One was written to 2; the other had its fourth star pressed and released. The events received were exactly `[0, Star, 2]` and `[1, Star, 4]`.
- `light_switch.riv`, two switches turned off and only the second reset. They read off and on.
- `drag_event.riv`. Writing `isClicked` on the first instance left the second `false`, and a missing path was rejected. The second instance received a press, two moves, and a cancel. Drag displacement was not asserted.

All 50 rounds then passed. Native Heap went from 149732 to 144460 KiB and Graphics from 7012 to 7016 KiB. The six PNG files are byte-identical to the older `symmetric` run. This package also contained the unused rating script. The samples were packaged separately afterwards, with the default scene and the native library unchanged.

**With validation layers**, PID 27357, `build/input/vvl/`. After the split, 50 more rounds ran with the Vulkan validation layers and Thread Safety. Native Heap went from 218308 to 215556 KiB and Graphics from 7012 to 7016 KiB. The six PNG files are identical to the ordinary run. The only two errors were the device extension dependency and the reuse of the presentation semaphore, which an empty host also reproduces (see below). There was no 01762, image layout, or thread conflict error. The sample's private validation settings were deleted after the test.

**Extra probes**, PID 29008, `build/inputs-extra/`, with the same native library and test files from the pinned Runtime:

- `state_machine_triggers`: firing `Trigger 1` made `Timeline 1` appear only on the first instance.
- `data_binding_test`: after an advance, `artboard-1` read back width 203.25, the text `Rive 中文`, RGBA `03c71283`, and `orient=true`. The other instance kept 100, `bound text`, red, and `false`.
- `data_binding_test_triggers` accepted a bound trigger.
- `focus_traversal` accepted Tab press and release and rejected ordinary text.
- `scroll_test` returned 1 for a scroll at the center.

These probes checked return values and read-back values only. Text layout, scroll distance, and the animations that follow a trigger were not verified.

**Rating sample without diagnostics**, PID 29697, `build/input/official/`. It was built with `RIVE_SAMPLE=rating bash scripts/android.sh --offline`, installed as described under [Reproduce](#reproduce), and started with `adb -s "$ANDROID_SERIAL" shell am start -S -W -n dev.riveatlas.sample/.Atlas`. After `OnGodotMainLoopStarted`, `adb -s "$ANDROID_SERIAL" shell input tap X 530` tapped X = 340, 950, 1556, 1102, and 1402 in turn on the 2400×1080 landscape screen.

The screenshots before and after the blank tap are byte-identical. The four star taps returned exactly four `Star` events, 1, 5, 2, and 4, and the center pixels of the five stars agree with the on-screen text. A pilot run mistook the splash screen for the initial state; it is kept under `pilot`. The OPPO was left on the rating sample.

### iOS: built and signed, not run

`build/Atlas.app` and `build/input/official/Atlas.app` are the development-signed acceptance and rating packages. The iPhone reported `passcodeRequired: true`, so the interactive version was not installed. The plan after unlocking was to check the default package with the commands below, then install the rating package, tap stars, and compare the star count with the Godot label.

### Not verified at this revision

Real concurrent multi-touch, the mouse, a hardware keyboard, text editing, and enum bindings.

## 5bb45bc8: the original boolean-only version on both platforms

These results are for the version that exposed only `set_bool`. They do not cover the interactive API. The same standalone sample passed on both devices, and the result holds only for that standalone sample under the conditions in the [integration guide](GUIDE.md).

Both platforms used the official Godot 4.8 release templates. The APK was debug-signed and the iOS app development-signed. `apksigner verify` and `codesign --verify --deep --strict` passed.

| Device | Rendering | Independent launches of the fixed build | Round 50 screenshot |
|---|---|---|---|
| OPPO PGAM10, Android 14, Adreno 644 | Vulkan 1.1.128 | Original sampling: two ordinary and one with validation layers. Symmetric sampling: one ordinary. Each ran 50 rounds and then became interactive. | 1200×565, plus the raw 1032² atlas |
| iPhone 16, iOS 27.2.1 | Metal | Symmetric sampling: one with validation and two ordinary. Each ran 50 rounds and then became interactive. | 1200×553, plus the raw 1032² atlas |

The procedure was the create and destroy rounds described under [What the acceptance sample checks](#what-the-acceptance-sample-checks), without the interactive API checks and without the concurrent upload.

At frame 39 the middle actor served as the reference. On the OPPO the left and right distances were 12.24 and 0.26. The raw atlas was read from the rendering device only after frame 95, and the session was closed right after.

The first frame was visible on the OPPO. Godot's tracker starts the image at `UNDEFINED`, though, and the first layout transition is allowed to discard existing contents. This one device's result does not guarantee a valid first frame on other GPUs.

### Android: Graphics growth fell from 4168 to 4 KiB with symmetric sampling

The first three launches took screenshots and read the atlas back only in round 50. The fourth launch kept `libriveatlas.so` byte-identical and did the same sampling in round 5 as well. Graphics then read 7012 → 7016 KiB and Native Heap 151840 → 146920 KiB.

This supports the reading that the earlier difference was the one-time cost of the first readback and screenshot, and that no extra atlas was retained between rounds 5 and 50. The allocator itself was not traced. `symmetric/early/` keeps the round 5 files; its six PNG files are byte-identical to round 50 and to the first three launches.

Raw output is in `build/review/<directory>/`: `console.log`, `atlas.txt`, `5.mem`, `50.mem`, and the PNG files. The table gives round 50 minus round 5.

| Directory | PID | Native Heap (KiB) | Graphics (KiB) |
|---|---:|---:|---:|
| android1 | 8564 | +5272 | +4168 |
| android2 | 9487 | +1932 | +4168 |
| vvl | 10637 | +9200 | +4168 |
| symmetric | 14313 | −4920 | +4 |

`vvl/console.log` lists `Loaded layer VK_LAYER_KHRONOS_validation`, Core Checks, and Thread Safety. Up to `PASS` there was no image view 01762 error and no layout or thread conflict error.

**The host as a whole still produced two validation errors.** At device creation, `VK_KHR_spirv_1_4` was enabled without `VK_KHR_shader_float_controls` (01387). The binary semaphore used for presentation could also be reused too early. The bridge uses the existing device and submits without semaphores.

A control run isolated these errors from the plugin. It used the same package name, template, validation layers, and `project.godot`, with both Rive libraries and the extension removed and only an empty `Node2D` scene left. That run, PID 12147, showed both kinds of error as well: the device error once and the semaphore error twice (`control/console.log`). This does not prove the queue is safe under other loads. The sample's private validation settings were removed after the control run and the ordinary sample was reinstalled.

### iOS: the two ordinary launches produce six identical PNG files

All three `check.sh` runs passed. `build/review/ios1` to `ios3` keep the PIDs, logs, reports, and images. The Godot release template on iOS does not print progress to the console, so the authority is `PASS interactive` in `Documents/atlas.txt` inside the app container. The first check was taken too early; the evidence was collected again after the same PID had written `PASS`.

| Directory | PID | Metal queue class | Footprint, round 5 → 50 (KiB) | Change (KiB) |
|---|---:|---|---|---:|
| ios1 | 22061 | MTLDebugCommandQueue | 402738 → 411346 | +8608 |
| ios2 | 22069 | AGXG17FamilyCommandQueue | 409586 → 390674 | −18912 |
| ios3 | 22072 | AGXG17FamilyCommandQueue | 391762 → 389698 | −2064 |

`ios1/console.log` confirms `Metal API Validation Enabled` and shows no Metal validation error. The garbage-bytes probe prints one `Bad header` line per round. Relaunching with `--terminate-existing` leaves a signal 9 at the end of the previous console log.

Frames 15, 39, 63, 91 and the raw tiles are byte-identical across all three launches. The first frame is also byte-identical between the two ordinary launches (SHA-256 `201504a8…`). Only the validation launch differs (`7c015748…`): all three jellyfish are complete, 2.06% of the pixels differ, and the largest difference is 2/255 per channel. The cause is unknown. See `ios2/cmp.log` and `ios3/cmp.log`.

Each launch printed one `NSMapGet` empty-table message. The same host with the extension list, the Rive framework, the scripts, and the assets removed, leaving an empty `Node2D` scene, prints it too (PID 22078, `build/review/control/ios.log`). The message does not need the bridge.

The stress tests and touch experiments in [PERFORMANCE.md](PERFORMANCE.md) do not widen the scope of this acceptance run.

## Reproduce

Install Pillow in the Python 3 environment on your `PATH`; 13.0.0 was used. Follow the [build instructions](GUIDE.md#run-the-rating-example) and run only on devices you are authorized to use. Set `ANDROID_SERIAL` and `IOS_UDID` yourself. The recorded runs used the IDs in the table at the top.

```bash
adb -s "$ANDROID_SERIAL" install -r build/apk/outputs/apk/debug/Atlas-debug.apk
python3 scripts/record_android.py "$ANDROID_SERIAL" build/repeat/android1
python3 scripts/record_android.py "$ANDROID_SERIAL" build/repeat/android2
for f in atlas{0,15,39,63,91}.png tiles.png; do cmp build/repeat/android{1,2}/"$f"; done

# Enable the validation layers inside the APK. No global phone setting is changed.
curl -fL https://github.com/KhronosGroup/Vulkan-ValidationLayers/releases/download/vulkan-sdk-1.4.363.1/android-binaries-1.4.363.1.zip -o deps/layers.zip
echo '2c17b00a95b18fd63244b27332ef86f45c9269769f798a6261ce80b869c41af4  deps/layers.zip' | shasum -a 256 -c -
unzip -p deps/layers.zip '*arm64-v8a/libVkLayer_khronos_validation.so' > deps/libVkLayer_khronos_validation.so
VALIDATE_VULKAN=1 bash scripts/android.sh
adb -s "$ANDROID_SERIAL" install -r build/apk/outputs/apk/debug/Atlas-debug.apk
printf 'khronos_validation.thread_safety = true\nkhronos_validation.report_flags = error,warn,info\n' | adb -s "$ANDROID_SERIAL" shell 'run-as dev.riveatlas.sample sh -c "cat > vk_layer_settings.txt"'
python3 scripts/record_android.py "$ANDROID_SERIAL" build/repeat/vvl
grep -E 'Loaded layer|Thread Safety|ERROR: Vulkan|VUID-|vkQueueSubmit\(' build/repeat/vvl/console.log
adb -s "$ANDROID_SERIAL" shell run-as dev.riveatlas.sample rm vk_layer_settings.txt

xcrun devicectl device install app --device "$IOS_UDID" build/Atlas.app
mkdir -p build/review/ios1
xcrun devicectl device process launch --device "$IOS_UDID" --terminate-existing --console -e '{"MTL_DEBUG_LAYER":"1"}' dev.riveatlas.sample >build/review/ios1/console.log 2>&1
# In another terminal, once the same process has written PASS interactive:
bash scripts/check.sh ios "$IOS_UDID" build/review/ios1
# For the two ordinary launches, drop -e and its argument and write to ios2 and ios3.
for f in atlas{0,15,39,63,91}.png tiles.png; do cmp build/review/ios{2,3}/"$f"; done
```

`scripts/record_android.py` starts the sample, records its log, takes a `dumpsys meminfo` snapshot at each memory marker, waits for `PASS interactive`, and then runs `scripts/check.sh`. With `VALIDATE_VULKAN=1`, `scripts/android.sh` verifies the layer library, packages it, and starts Godot with `--gpu-validation`.

`check.sh` verifies the local C++ source digest, the digest of the packaged `stage.gd` against the local script, and the PID of the running process. The first three reports of the 5bb45bc8 baseline predate the script digest, and the newer check rejected the old `android1` report even though its PID was correct.

Raw output and signed packages are not in Git. These SHA-256 values identify the 5bb45bc8 baseline builds made on this machine. A new signed build is not expected to match them.

```text
5bb45bc8e45daf8433d0b48e46645453e33a25924766c145adc5517a009a60fd  src/atlas.cpp
ec4b43fb396dce5663c681add753daa8e93d2a84286c929721fcdab9ba870469  regular.apk
35ceb508ceda568b0616e6c664eedcf28a51e5a5d74f56922b755fbf0b868ec1  APK with Vulkan validation
2d135c7751caee57110793fb9330ca5c96cd38eca24996f332e25cc8853c6ab4  example/stage.gd (symmetric)
fefe3a4da30909ab6bb4bb60e16ab8c4a1b19eb570aa7fc66cd7578748e527e5  symmetric/sample.apk
b58b5d64bed1b48e7f07f3b9387f674015b6b3c9eac89db98a14f5b95f70908b  Atlas.pck (symmetric)
37e54972b412231bf38abcd7ea1239e6bb00fbe012b89910b263c14a8469bb76  android/atlas39.png
```

## Known gaps

The Android startup log reports read error 19 for `project.binary` and an unset `xr/shaders/enabled`. The host packages only the text `project.godot`; the engine falls back to it and runs normally.

Never tested on any revision:

- Unloading and recreating the native host
- Suspend and resume
- Device loss
- Long-term memory trends
- Other GPUs, desktop, and simulators
- Simultaneous dragging with two fingers
- A real OS interruption of a gesture

Neither phone has coverage here for the mouse, a hardware keyboard, text editing, or enum bindings.

A RID being unregistered does not prove that the process leaks nothing. Performance is covered in [PERFORMANCE.md](PERFORMANCE.md), and the licensing and ABI questions in the [integration guide](GUIDE.md#before-you-ship).
