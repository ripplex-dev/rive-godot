# Performance measurements

Revision `a9be911a` was measured on both phones: Vulkan v2 on the OPPO and the tracked Metal texture on the iPhone 16.

These are frame-rate, load-time, and memory measurements from a stress scene on the two test phones. The latest OPPO run used `583ffe4f`. The [integration guide](GUIDE.md) covers building and the API, and [VALIDATION.md](VALIDATION.md) covers correctness.

The headline result: on the OPPO, with 144 rotating tori, two Rive panels, and 16 jellyfish all playing, choosing a 192-pixel tile to match the size the jellyfish are displayed at reaches about 60 FPS. Large or close-up artwork should still get the tile size its on-screen sharpness needs.

## Holding the file removed repeat imports on OPPO

Revision `583ffe4f`, benchmark `8820148a`, PGAM10 PID 10834, no validation layer, `build/parity/ab`. After the five stress steps, the driver opened one 512 px `data_viz_demo` panel 24 times in the same process. It kept bytes in memory for every case. Each group had four visits, ordered release / file / pool / pool / file / release. The test asserts one import per unretained visit and zero on retained visits, and no live sessions or contexts between groups.

| Policy | Preload per group | First visit after preload | Repeat open | Repeat through post-draw | Close |
|---|---:|---:|---:|---:|---:|
| Release all | 0 ms | 454 ms | 209.4 ms | 452.4 ms | 22.2 ms |
| Hold file | 215 ms | 245 ms | 3.2 ms | 14.9 ms | 14.2 ms |
| Hold file and one pooled surface | 227 ms | 243 ms | 5.0 ms | 16.2 ms | 14.2 ms |

First visit and repeat through post-draw both include open and end at Godot's `frame_post_draw`, not display scanout. Preload and first visit are medians of two observations each. Repeat columns and close use six observations each (visits 2–4). The file removes repeat work; it does not eliminate the first draw. Prepare both the file and a first render before a time-critical transition. Leave pooling off unless the target workload benefits. These numbers do not measure process launch, disk reads, peak memory or iOS.

The preceding 144-torus, 18-actor workload ran at 59.99, 59.97, 59.98, 60.03 and 59.57 FPS. The first step still took 1,271 ms to set up and 1,796 ms for the first frame interval. The first four state traces matched; forced replay in step five had 10 intervals above 25 ms. These five steps intentionally release every file to preserve the historical comparison.

## What to take from these numbers

- **Size tiles to what is displayed.** On the OPPO, shrinking 16 jellyfish tiles from 512 to 192 pixels moved the scene from about 53 FPS to 60 FPS on revision `fd64bbaa`. The animation state was identical frame for frame; only the render resolution changed.
- **Preload during a transition.** On the OPPO, the first 512-pixel run took 1.23 seconds to prepare and another 1.50 seconds to draw its first frame. The subsequent 192-pixel runs took about 1.21 seconds to prepare and another 0.47 seconds to draw. Create and advance the atlas on the render thread before showing it.
- **`reset_actor` replays from the start, at a cost.** It makes a toggle take effect in the same frame but interrupts the running transition and adds slow frames. Call it only when an animation must restart. Do not reset on ordinary hover.
- **A boolean input is not a receipt.** Writing an input does not mean the animation has switched. See [below](#a-boolean-input-is-not-a-receipt-for-a-finished-transition).

## How to read the tables

Every run used the standalone sample. There were no background uploads in the stress scene and no production app was run.

Frame intervals are the spacing between consecutive Godot `frame_post_draw` callbacks. They are not the rate at which frames reach the physical display. The project caps the frame rate at 60 FPS.

Results are grouped by plugin revision, named by the first eight hex digits of the SHA-256 of `src/atlas.cpp`, newest first. Compare each phone with its own previous run.

| Section | Revision | Device |
|---|---|---|
| [Tracked Metal texture](#a9be911a-on-the-iphone-16-metal) | a9be911a | iPhone 16 |
| [Vulkan v2](#a9be911a-on-the-oppo-vulkan-v2) | a9be911a | OPPO |
| [Patched template](#fd64bbaa-on-the-patched-template-oppo-vulkan) | fd64bbaa | OPPO |
| [After review](#693956e7-iphone-16-metal) | 693956e7 | iPhone 16 |
| [Interactive version](#452f8058-tile-size-comparison-in-one-process-on-the-oppo) | 452f8058 | OPPO |
| [Boolean-only baseline](#5bb45bc8-boolean-only-baseline-on-both-phones) | 5bb45bc8 | both |

## Repeat the five-step benchmark

Follow the [build guide](GUIDE.md#run-the-rating-example) with `RIVE_SAMPLE=benchmark` instead of `rating`. This packages [the same driver](example/benchmark.gd) as `stage.gd` and includes the three pinned test assets. Use the ordinary build without validation layers. Record the PID at launch, keep the app in the foreground and wait for `BENCH PASS` from that PID. Copy the entire `ab` directory into a fresh output directory. On Android, use `adb -s "$ANDROID_SERIAL" exec-out run-as dev.riveatlas.sample tar -C files/ab -cf - . | tar -xf - -C "$OUT"` with an empty `$OUT`. On iOS, use the `devicectl` command below with a new destination. Run from the matching source checkout:

```bash
python3 scripts/benchmark.py android "$OUT" "$PID"  # use ios for Metal
```

The report checks the PID, renderer, source hashes, completion, frame sequence and state transitions. Keep each run's CSV files together. They contain no run ID, so never mix directories. Android reports -1 for footprint. The recorded `a9be911a` runs use the native source from `f783edd` and driver `b43440cb`.

## 2dd1a529 on the OPPO: source preview

PID 11718, `build/preview/oppo-bench`, validation off. The five steps passed the checked-in report. With 144 tori, two panels and 16 actors, the two 512-pixel steps averaged 53.31 FPS each. The ordinary 192-pixel steps averaged 60.04 and 59.99 FPS (P95 17.33 and 17.27 ms). None of these four steps exceeded 25 ms after warmup. Forced replay at 192 averaged 59.99 FPS but had 10 frames over 25 ms. Initial setup took 1.18 seconds and the first interval was 1.70 seconds.

## a9be911a on the iPhone 16: Metal

PID 23544. The `b43440cb` driver, three Rive files and project settings matched the previous iPhone pack byte for byte. All 1,800 animation masks matched the earlier iPhone run. Each step measured the last 300 of 360 frames.

| Tile size, in run order | Average FPS | P95 frame interval (ms) | Frames over 25 ms | End footprint (MiB) |
|---|---:|---:|---:|---:|
| 512 | 59.93 | 16.97 | 1 | 582.5 |
| 192 | 60.08 | 16.83 | 0 | 568.2 |
| 192 | 60.09 | 17.08 | 0 | 566.5 |
| 512 | 60.09 | 16.85 | 0 | 582.7 |
| 192, forced replay | 60.09 | 16.91 | 0 | 575.3 |

Setup took 186–213 ms, followed by 5–18 ms to the first draw callback. The only interval above 25 ms was 30.59 ms in the first step. Both 512 steps ended about 15–19 MiB above the previous revision. These are snapshots with the scene still loaded, not measurements after release or a sustained thermal test. Local evidence: `build/atlas-v2/iphone-dec13/ab/full/`.

## a9be911a on the OPPO: Vulkan v2

PID 30509, validation layers off. The ordinary `stage.apk` was repackaged with the same `b43440cb` driver and two panel files as the previous run. The project settings, driver and three Rive files matched the previous APK byte for byte. Each step measured the last 300 of 360 frames. All 1,800 animation masks matched the previous run.

| Tile size | Average FPS | P95 frame interval (ms) | Frames over 25 ms |
|---|---:|---:|---:|
| 512 | 53.40 / 53.36 | 19.71 / 19.66 | 0 / 0 |
| 192 | 60.00 / 60.03 | 17.53 / 17.25 | 0 / 0 |
| 192, forced replay | 60.01 | 17.41 | 9 |

The first 512 step took 1.21 seconds to prepare and another 1.57 seconds for the first draw. The two ordinary 192 steps took 1.16–1.21 seconds to prepare and another 0.50–0.52 seconds to draw. Forced replay peaked at 30.19 ms. This short run does not measure sustained thermal performance. Local evidence: `build/atlas-v2/oppo-dec13/ab/`.

## fd64bbaa on the patched template: OPPO, Vulkan

PID 9084, validation layers off, Swappy not enabled. The stress driver is the same `b43440cb` used in the sections below. Each step ran 360 frames and the last 300 were measured. The two panels stayed at 512 pixels; only the tile size of the 16 jellyfish changed. Where a cell has two values, they are the two runs at that tile size.

| Tile size | Average FPS | P95 frame interval (ms) | Frames over 25 ms |
|---|---:|---:|---:|
| 512 | 52.97 / 53.02 | 20.14 / 19.94 | 0 / 0 |
| 192 | 59.99 / 60.03 | 17.27 / 17.27 | 0 / 0 |
| 192, forced replay | 60.02 | 17.46 | 9 |

This revision also changed the engine build parameters, so the difference in frame rate from the older sections cannot be attributed to the queue lock alone.

The first four steps show the same state on every frame. In the forced-replay step, all 12 toggles read the expected state on the frame of the switch, and the slowest frame took 28.38 ms.

Preparing the ordinary 192-pixel step took about 1.21 seconds both times, and the first frame needed another 464 to 473 ms. The first entry into 512 in this process took 1.23 seconds to prepare and another 1.50 seconds for the first frame. Sustained thermal throttling was not covered.

### Reproducing the OPPO run

`build/locked/ab` on the test machine keeps the APK, the script, screenshots, run logs, and CSV files. The run reuses `build/ab/stage.gd` and the assets listed under [Workload](#workload). In the `build/assets` of an ordinary acceptance package, `stage.gd` is replaced and the two panel files are added, then `gradle -p android assembleDebug --offline` builds the APK. After `PASS`, each result file is fetched with `adb -s "$ANDROID_SERIAL" exec-out run-as dev.riveatlas.sample cat files/ab/<file>`.

```bash
sed 's@build/ab@build/locked/ab@g' build/ab/report.py | python3 -
```

This recomputes the frame numbers, digests, states, and frame intervals. The stress script exists only on the test machine.

## 693956e7: iPhone 16, Metal

PID 22119, with 144 rotating tori, two 512-pixel panels, and 16 jellyfish. The run reuses the OPPO driver `b43440cb`. Each step ran 360 consecutive frames, and the statistics cover the interval between Godot draw callbacks over the last 300.

| Jellyfish tile size, in run order | Average FPS | P95 (ms) | Frames over 25 ms |
|---|---:|---:|---:|
| 512 | 59.94 | 16.98 | 1 |
| 192 | 60.10 | 17.02 | 0 |
| 192 | 60.11 | 17.01 | 0 |
| 512 | 60.09 | 16.83 | 0 |
| 192, forced replay | 60.10 | 16.89 | 0 |

Initializing each of the five steps took 184 to 204 ms, and the first callback came another 5 to 14 ms after initialization finished. Footprint at the end of each step was about 563 to 572 MiB. Preloading is still required. This short test did not cover sustained heat or system memory pressure.

The first four steps show the same state on every frame, but during continuous toggling some frames had every jellyfish off. In the fifth step, with an explicit reset, all 12 toggles hit the expected odd or even combination on the frame of the switch.

### Reproducing the iPhone run

While the local script `bash build/cancel/verify-ios.sh ab` was polling, the file transfer was interrupted. The original process carried on to `PASS`. The complete results were then fetched with:

```bash
xcrun devicectl device copy from --device "$IOS_UDID" --domain-type appDataContainer --domain-identifier dev.riveatlas.sample --source Documents/ab --destination build/cancel/ab/full
```

The recomputation uses `build/ab/report.py` with its base pointed at `build/cancel/ab/full`, the PID taken from the parent directory's `ios.pid`, the driver taken from `build/ab/stage.gd`, and the backend check set to Metal. It verified the process, both source digests, the frame numbers, and the states; see `build/cancel/ab/report.txt`. The raw data exists only on the test machine.

## 452f8058: tile size comparison in one process on the OPPO

The original recomputation script and raw data exist only in the ignored `build/` directory on the test machine. The five-step driver is now tracked as `example/benchmark.gd`. The original report checks the C++ digest of the time, so it cannot be pointed at 693956e7. These frame rates are not measurements of that later revision.

OPPO PID 28207. The jellyfish were kept at about 179 pixels on screen in a 1200-pixel-wide viewport, and the gauge and chart panels stayed at 512. The steps ran in the order 512, 192, 192, 512, at 360 frames each, and the last 300 frames were compared. The 16-bit animation state on every frame is identical across all four steps; the tile size changes only the render resolution.

| Tile size | Average FPS | P95 frame interval (ms) | Frames over 25 ms |
|---|---:|---:|---:|
| 512 | 49.41 / 48.83 | 34.55 / 35.02 | 65 / 69 |
| 192 | 60.07 / 60.02 | 17.50 / 17.76 | 0 / 1 |

### Forced replay costs frames

A fifth step used 192 pixels. Every 30 frames it called `reset_actor` on the 8 actors about to be switched back on, and only then wrote the input. All 12 toggles read the expected odd or even animation combination on the frame of the switch. The price is that the running transition is interrupted: the average fell to 57.9 FPS, P95 rose to 25.38 ms, and 19 frames exceeded 25 ms.

### Loading and resetting

A separate full ramp up and down, PID 26379, ran at about 60.1 FPS with 4, 8, and 16 jellyfish at 192 pixels. The first load of 16 still needed 1198 ms to prepare and 484 ms for the first frame, with PSS at 384.3 MiB.

With the file and the atlas kept alive, resetting all 16 actors took 14.7 to 18.9 ms, and advancing only the jellyfish through to the draw callback took another 5.9 to 6.7 ms. That is not the same as cold-creating three sessions. The recommendation is to load and draw ahead of time during a transition, and to spread resets over several frames when a scene reuses its actors.

Sustained thermal throttling was not tested. The interactive version was not run on the iPhone, and the older iPhone results below do not carry over to it.

### Reproducing these runs

On the test machine, `python3 build/ab/report.py` and `python3 build/sized/report.py` recompute the results. The drivers, logs, CSV files, and screenshots are kept in those directories. Both collections stopped `logcat` after the device had written `PASS` and then fetched the data with `adb -s "$ANDROID_SERIAL" exec-out run-as dev.riveatlas.sample tar -C files/ab -cf -` (`files/stress` for the ramp). The older scripts described below check the old source digest and cannot be used on the interactive version.

## 5bb45bc8: boolean-only baseline on both phones

Both phones ran the same `src/atlas.cpp` (`5bb45bc8…`) in an ordinary package without validation layers: OPPO PID 18849 and iPhone PID 22076. Each step ran 360 frames with a fixed advance of 1/60 second, and the first 60 frames were left out of the steady interval.

Each cell shows average FPS and the 95th-percentile frame interval while ramping up.

| Scene | OPPO, Vulkan | iPhone, Metal | Android PSS / iOS footprint (MiB) |
|---|---:|---:|---:|
| 3D only | 60.2 / 19.0 ms | 60.1 / 17.1 ms | 250.7 / 379.2 |
| Plus 1 jellyfish | 60.0 / 18.5 ms | 60.1 / 16.8 ms | 355.7 / 473.5 |
| Plus the car gauge | 60.0 / 17.6 ms | 60.1 / 17.0 ms | 368.8 / 541.5 |
| Plus the data chart | 60.1 / 17.7 ms | 60.1 / 16.9 ms | 384.5 / 556.0 |
| Two panels and 4 jellyfish | 60.1 / 17.4 ms | 60.1 / 16.9 ms | 381.1 / 553.0 |
| Two panels and 8 jellyfish | 54.0 / 34.2 ms | 60.1 / 16.8 ms | 383.8 / 554.6 |
| Two panels and 16 jellyfish | 47.7 / 34.0 ms | 60.1 / 16.8 ms | 386.6 / 560.4 |

### Loading stalls more easily than steady playback

With 16 jellyfish, the three `open()` calls took 514, 515, and 164 ms on the OPPO and 78, 105, and 1.5 ms on the iPhone. Total preparation, including reading the files and creating the sprites, was 1197 ms on the OPPO and 186 ms on the iPhone. The first frame then needed another 470 ms and 5.2 ms to reach the draw callback, of which the first advance and submit accounted for 467 ms and 4.5 ms.

The OPPO log shows a fallback to depth/stencil with 4× MSAA. Nothing shows that this is the bottleneck. Create sessions ahead of time during a transition and show them only after the first draw has finished. The rendering device must not be used from a background thread.

### Steady state and recovery

In the steady interval with 16 jellyfish, 77 of 300 frames exceeded 25 ms on the OPPO and none did on the iPhone. After dropping back to 4 jellyfish, the OPPO returned to 60.1 FPS. Destroying and rebuilding 16 jellyfish three more times in a row gave 47.6, 47.5, and 47.6 FPS on the OPPO and 60.1 FPS each time on the iPhone.

After each step was closed, the session and context counts returned to zero. Each step was rebuilt from scratch, which is not the same as the way back down in an older experiment that kept idle instances alive.

### Memory figures are whole-process snapshots

Android triggered `dumpsys meminfo` at warm-up frame 23. iOS read `phys_footprint` at the end of each step. Readings were also taken before and after every `open`. The figures in the table are snapshots of the whole host taken in different ways on the two platforms. They include caches, graphics resources, and engine cost, and they cannot be read as the net allocation or the peak of a single instance. Sustained thermal throttling was not tested.

### A boolean input is not a receipt for a finished transition

The test alternated `BodyisHover` between the odd and even actors every 30 frames. A pilot assumed that the target state is always reached 20 frames after an input, and on both phones it found the state still off at frame 85.

The test was changed to record, on every frame, the state bits derived from the animation names that were really playing, and to compare a single jellyfish, the mixed load, repeated creation, and both platforms. The result was the same everywhere. The first jellyfish entered the on state only at frames 5, 125, and 245. The re-enables at frames 65, 185, and 305 did not take effect immediately. A single jellyfish reproduces it.

A boolean input therefore cannot be treated as an acknowledgement that the animation has finished switching. The cause was not found.

## Workload

Godot's Mobile renderer, 144 rotating `TorusMesh` instances, and two directional lights, one of which casts shadows. With 16 jellyfish this comes to about 490,000 primitives and 147 Godot draw calls.

The jellyfish share one atlas and each panel has its own. Every instance advances the first state machine of the default artboard. The scene creates and uploads resources on the render thread only. The top of the chart extends past the viewport and some sprites overlap; the layout exists only to create load. A panel being on screen does not mean business data was bound to it.

The assets come from the Runtime test directory pinned in the [integration guide](GUIDE.md#pinned-inputs-and-toolchain):

```text
jellyfish_test.riv
15dff94e81d940b95b412e65f3122196ecae06e73a1f1c0ab98f4f4b6737ba47  car_widgets_v01.riv
7e50bfe3a47824908d71c5959f7ab6ccc96f78c0c24cb056ed0f772dc3ddae0c  data_viz_demo.riv
```

They were used for local verification only. The baseline stress driver is `build/perf/stage.gd`, SHA-256 `e088847848f146c801ecb6af0b0ad48ee19835f19b3395fab435ba8c26fe8acd`. Raw logs, per-frame CSV files, and screenshots are in `build/perf/{android,ios}`. Running `python3 build/perf/report.py` from the repository root on the test machine recomputes `build/perf/results.txt`. The experiment packages, test drivers, and assets are not in Git.

## Early switch probe, superseded by the touch tests in VALIDATION

This probe predates the pointer API. At the time the acceptance build exposed only `set_bool`, and the jellyfish sample decided in Godot which region a touch landed in. A standalone probe in `build/ui/` instead mapped a Godot `InputEventScreenTouch` back to the matching sprite and artboard coordinates and sent `pointerDown` and `pointerUp`, without writing `On` by hand. The probe was never merged into `src/atlas.cpp`. For touch results on the current API, see [VALIDATION.md](VALIDATION.md).

OPPO PID 20178, with the Runtime's `light_switch.riv` (SHA-256 `d1e4227b1c9817d07466bf52255d4aec22cf73654d0d875e48a7e2a0826a62c2`) as two instances in one atlas at scales 1 and 0.75. `adb -s "$ANDROID_SERIAL" shell input tap` tapped blank space, left, right, left, and right. Rive's internal `On` values read 11, 01, 00, 10, and 11 in turn. The full-screen screenshots after the blank tap and after returning to the start are byte-identical to the initial one. Logs and screenshots are in `build/ui/android/`.

This verified only a single-point press and release on Android. It did not verify iOS touch, dragging, multi-touch, event delivery, data binding, or scripting. Both phones were returned to the acceptance build afterwards.
