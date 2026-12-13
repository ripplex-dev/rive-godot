# Rive Unity parity audit

**Keep the official runtime. Share the file before pooling textures.** The comparison and acceptance backlog below describe the pre-port snapshot. The [current API](GUIDE.md#api-reference) separates P0 file ownership, P1 scheduling, P2 target layout and pooling, and P3 media and data binding. See [device coverage](VALIDATION.md) and [handoff measurements](PERFORMANCE.md). A checked build is not a claim that all upstream tests passed.

Snapshot: [Godot bridge 59b883d](https://github.com/ripplex-dev/rive-godot/tree/59b883dee0a8c114e9db6b9434fd702882c1c607), [Unity 0.5.3-canary.326][unity], [C++ runtime d3a30b8][runtime], 2026-12-13. This is a source and binary comparison, not a Unity benchmark or a claim of compatible APIs. The [next four Unity commits](https://github.com/rive-app/rive-unity/compare/536ec62f5ee977c4db36b164a5c74ddce23c762e...9cf3cee64831be70d1e101476bec9bb0b8f387d2) changed libraries, `.rive_head` and the package manifest, not the C# sources. Do not mix those binaries with these headers.

## The host controls how long a shared file stays warm

1. Unity's [test host][host] acquires an asset with `Addressables.LoadAssetAsync` and releases it separately. The package runtime does not call Addressables. Keeping the source asset available and keeping a decoded file alive are distinct operations.
2. [File.Load][file] uses the Unity object ID for `Asset` and `TextAsset`, or an explicit integer for bytes. [FileLoader][loader] checks the weak entry, increments the count on a live hit and returns the same object. The ID is the identity, not a check of byte equality. A custom loader bypasses this cache. Failed imports clean up internally loaded assets.
3. [RiveWidget][widget] owns the load it makes from an asset. When passed a `File`, it borrows it. [ArtboardLoadHelper][helper] creates a separate artboard, state machine and binding per widget. Changing the widget does not require another file import. It disposes the old machine before the artboard.
4. [StopRendering][panel] unregisters the panel from the target strategy. This is distinct from stopping ticks or disposing a widget. On the last counted file disposal, the loader removes the entry, unreferences the native file and unloads only its own external assets. A weak entry cannot keep anything warm on its own.

**Handoff test:** A holds file F. B acquires the same version of F before A leaves. Close A, interact with B, then close B. Expect one import, two independent machines, one final release. Reverse the order with no overlapping owner: expect two imports. To bridge a gap, the host explicitly retains F across it. Retaining bytes or a pool slot is insufficient. Keep downloads, version selection, eviction budgets and persistence in the host. No global timer, LRU or scene identifiers in the plugin.

## What the mobile libraries actually provide

I checked [the pinned files](SHA256SUMS), matched both `.rive_head` values and compared the 201 distinct managed `extern` names against arm64 symbols. The device archive contains 201; Android exports 200. The only difference is `RiveRegisterRenderingPlugin`, [called only for WebGL and Apple players][native]. Both contain `loadRiveFile`, `makeRenderQueue`, `getRenderCommandBufferCallback` and `UnityPluginLoad`. This checks names, not signatures, initialization requirements or ABI stability.

The public Unity snapshot contains C# and binaries. Its iOS `rive_unity.h` is a comment. The public runtime tree has the C++ engine, not the implementations of those Unity entry points. [RenderQueue][queue] passes Unity render buffers and command indices via `IssuePluginEventAndData`; even Vulkan texture availability can be deferred. A Godot RID cannot be substituted for a Unity render buffer. There is no demonstrated standalone contract for the Unity file entry points either. Keep using the [existing C++ link](scripts/plugin.sh) and [platform-specific submission](GUIDE.md#the-android-template-patch). Context count, decoder threading, native upload scheduling and pipeline cache policy inside Unity remain unknown.

**Why a map of file pointers is unsafe here.** [Session and open](src/atlas.cpp#L420-L450) pass `ctx.get()` as the import factory. [File stores a raw factory][factory]. [An instance retains its file][instance] and [inherits the factory by default][clone]. Keeping the file reference alone does not keep the original context alive. The [flush contract][flush] also uses frame numbers to decide when GPU resources are recyclable. Two independent per-session counters cannot establish completion on a common context.

For the first port, give one reusable file handle ownership of its original factory/context and file. Let multiple targets referencing that handle use the same ordered submission and completion accounting. Keep other files isolated initially. This is a Godot implementation choice, **not** a claim about Unity internals. If that path fails pixel or lifetime tests, restrict sharing to instances on one target until fixed. Never silently reuse an import across device recreation. A different version or external asset set needs a different identity. Keep the old `open(bytes, …)` path private to its caller when no identity is supplied.

## Module comparison

Paths below refer to [package/Runtime][unity] unless linked elsewhere. “Partial” means related behavior exists, not that the upstream tests passed. The Godot side is [RiveAtlas](src/atlas.cpp), [Control](example/addons/rive/rive_control.gd), [the API guide](GUIDE.md#api-reference) and [device records](VALIDATION.md). The last column describes proposed work, not shipped features.

| Unity source and observable behavior | Current Godot behavior | Port or preserve |
|---|---|---|
| `Asset`, [File][file], [FileLoader][loader]: keyed and uncached loads, explicit disposal | Partial: one synchronous import per atlas, shared by 1–16 actors | Separate the loaded file from presentation. Use Godot strong references and a non-owning lookup, not a second manual count on top of `Ref`. |
| [Importer][importer], `EmbeddedAssetDataLoader`, [fallback loader][fallback], custom loader, image/font/audio references | Self-contained bytes only; no caller resolver | Port ID/type lookup, optional fallback, internal vs borrowed release and failure cleanup. Unity defers external work outside its locked callback. Do not re-enter native loading from a callback. |
| [Widget][widget], [load helper][helper], `WidgetStatus` | Named/default board and machine, reset and boolean/null errors | Keep actor isolation. Distinguish invalid file, missing board, missing machine and failed GPU setup. Test reloading while attached. |
| [Artboard][board], [StateMachine][machine], `SMIInput`, `Component` | Top-level bool, number, trigger, animation names; no equivalent component, nested input or direct text-run API | Add nested paths and text runs separately from VM strings. Test same names at two depths. |
| [Data binding][vm], `BindableArtboard`, global VMs | Automatic default VM; bool, number, string, color, enum and trigger by path | Missing manual/selected binding, global-only binding, nested VM replacement, image, font, list and artboard properties. Invalid selected names must not silently bind defaults. |
| [PropertyCallbacksHub][hub], `Orchestrator` | Read/write on demand; no VM change subscriptions | Capture before dispatch. Test unsubscribe, reentrant changes and disposal during a callback. |
| [ReportedEvent][events], `ArtboardLoadHelper.Tick` | Both poll before advancing. Godot copies reports and emits after a successful draw; Unity delivers before advance, optionally pools and skips polling without listeners | Specify ordering and payload lifetime. Preserve safe callbacks that close a session. Do not pool dictionaries retained by scripts. |
| [Panel][panel], `WidgetBehaviour`, `RenderObject`, `ArtboardRenderObject` | Fixed equal squares from one board; Controls can position tiles independently | A Unity panel composes ordered widgets. A Godot tile is not a Unity panel. Use Godot tree order for separate Controls; test layering and clipping for shared output. |
| [Orchestrator][orchestrator]: snapshot active panels, auto/manual tick, collect changes, prepare targets in LateUpdate | Caller advances and renders the whole atlas per call | Keep manual mode. Separate simulation and submission internally so two views cannot accidentally double tick a shared target. Test add/remove during dispatch. |
| [Panel defaults][panel], `PanelVisibilityOptimizer`, `DrawOptimizationOptions` | Control hide cancels input; every `advance` still draws and flushes every tile | Preserve ticks and event delivery independently of visibility. Test `DrawWhenChanged` against `AlwaysDraw`, first frame, reset, resize, reappearance and idle frames. |
| [Simple][simple], Unity's default strategy | One actor still uses the atlas path with padding | Reuse the single-output path. No need for a distinct Godot class solely to match a name. |
| [Pooled][pool]: texture and metadata pools, renderer lookup by texture, fixed or flexible overflow | No free-list or target reuse after close | Return only completed targets. Test limits, reuse, clearing previous pixels and final destruction. Initial collection capacity does not pre-render frames. |
| [Atlas][atlas], packing provider: scaled panels, padding, growth, repack, offset and scale updates | Static square grid, 2 px padding, 64–512 px tiles, one flush | Keep fixed layout for equal actors. For dynamic layouts, notify consumers of new texture **and** region. Existing Control caches its region on attach. |
| [Atlas batching][batch]: repack outranks redraw. `RedrawAtlas` visits every registered panel; one `AlwaysDraw` disables native dirt checking for the atlas | No batch invalidation or dirty check | Coalesce changes. Skip only a proven clean target. Redrawing only one tile after clearing the whole texture loses unchanged neighbors. |
| `RiveCanvasRenderer`, `RiveTextureRenderer`, `TextureHelper`, UI shader and material conversion | Premultiplied Control and `Texture2DRD` regions for sprites | Test alpha edges over light/dark, mixed 3D backgrounds, sRGB, inversion and matching input transforms. No Unity shader graph dependency. |
| [Fit][fit], `Alignment`, `LayoutScalingMode`, DPI and resize | Centered contain within a square | Missing fill, cover, width, height, none, scale-down, layout and selectable alignment. Use one forward/inverse transform for draw and hit testing. |
| [PanelRaycaster][ray], canvas/texture providers, optional pointer ID collapse | Distinct contacts, cancellation, hover, keyboard, text and scroll. `_has_point` checks a square even though `hit_test` exists | Preserve mobile cancellation and long press. Add explicit opaque, content-hit and ignore policies; test transparent holes over another control. Do not copy obsolete `Transparent`. |
| [AudioProvider][audio], `AudioEngine`, `SetAudioEngine` | Audio compile flags, no Godot mixer connection | Distinguish decoding an external clip from playback. Test actual output, sample rate, channels, pause and teardown before claiming audio. |
| `ProceduralRiveWidget`, procedural render objects, `Renderer.cs` drawing primitives | No public path/paint API | Prefer Godot drawing unless Rive must composite custom paths in the same pass. |
| `RenderTextureImageSource`, `TextureFrameProvider` under `RIVE_USING_EXPERIMENTAL` | Output from Rive only | Reverse streaming into a Rive image is separate. Defer until needed; test source loss and color conversion. |
| [RenderQueue][queue], `RenderPipelines` Built-in/URP/HDRP, renderer helpers | Mobile Vulkan v2 patched queue and tracked Metal texture, three command slots | Keep Godot-native submission and synchronization. Pipeline adapters, command buffer pools and camera hooks are Unity-specific. |
| [RendererCleanupHelper][cleanup], quit and reload hooks | Explicit close drains GPU work; last reference on the wrong thread deliberately leaks an open session | Unregister before destruction. End of Unity frame is not a GPU fence. Test close with work pending, teardown on the render thread and fresh host creation. |
| [RiveNative][native], `NativeUsageGuard`, loggers, package metadata | Build hashes, feature/symbol checks and runtime rejection; mobile only | Keep build checks. Surface missing extension and backend mismatch once. Do not claim desktop, editor, WebGL or simulator parity. |
| [Editor][editor], runtime inspector attributes, previews, project settings, playground, menu and platform tooling | No native editor preview or asset importer | Prioritize asset validation and dependency discovery. Skip Unity inspectors, material migration and WebGL preprocessing. |

## Port the tests in dependency order

All boxes below are **new acceptance criteria**. [Host tests](tests/test.gd) use a stand-in. Existing [device checks](VALIDATION.md#what-the-acceptance-sample-checks) cover independent actors, input and teardown, not shared-file lifetimes. Do not treat a previous native revision's device results as a pass for a new one.

- [ ] **File ownership**: start with [RiveFileTests lines 327–399 and 554–789][filetests]. Check overlapping and disjoint owners, explicit borrow, custom loader bypass, wrong version, failed import followed by retry, missing board, and last release. Count imports and live files in addition to sessions and contexts.
- [ ] **Two live targets**: render A and B from the same file with different sizes and states. Alternate submissions, drop either one first, keep animating the survivor, then recreate the host. Use [cleanup][cleantests] and [orchestrator reload][reloadtests] as lifecycle references. Check pixels, independent events and completion before reuse. Do not sample the Vulkan texture by readback between draws.
- [ ] **Panel and frame behavior**: port [panel][paneltests], [raycast][raytests], [widget][widgettests] and [golden][goldens] cases for ordering, auto/manual ticks, multitouch, resizing, idle input and visibility. Verify no missing wakeup and no double advance. Compare static and animated GPU submissions separately.
- [ ] **Target policy**: run [simple][simpletests], [pool][pooltests] and [atlas][atlastests] cases for registration, overflow, scale, growth, batched updates and cleanup. A pool must report its retained capacity and release it on destruction. Measure GPU memory after drain as well as warm steady state.
- [ ] **External assets and data**: adapt [external asset tests][oobtests], [binding tests][bindingtests] and [audio tests][audiotests]. Use borrowed and owned fixtures, missing assets, callback reentry and two instances. Keep these independent of host downloads.
- [ ] **Performance gate**: repeat the [device benchmark](PERFORMANCE.md) with the same scene and assets. Separate process start, first import, first visible draw, overlapping handoff and reopen after the last owner leaves. Include preloading time and peak memory. Compare 50 alternating opens/closes with and without validation on each physical platform. Reject stale pixels, broken interaction, validation errors or growing live counts even if timings improve.

File sharing removes duplicate imports **only on hits**. It does not speed up the very first import by itself. For cold starts separately measure first-use work: [FileImportOptions][options] can defer some animation, artboard and VM decoding, but not the default board, and retains bytes. It is off by default. There is no evidence here that the Unity plugin enables it, that it defers image uploads, or that it improves first paint. Keep it out of the parity baseline.

## Recheck on each update

The audit matched Git blob IDs for 125 runtime, 32 editor, 47 test/support and 7 example C# files. This inventory covers module families, not all method overloads. No Unity Editor, Unity test suite or device run was used for this comparison. The public [workflow tree][workflows] alone does not establish upstream test coverage. Follow [the distribution review](GUIDE.md#before-you-ship) and retain the [Unity MIT notice][license] when porting source.

After fetching the dependencies from the guide, run from this repository on the build Mac. Use a fresh directory for the pinned sources. The name check includes experimental declarations, not just active platform defines.

```bash
set -eo pipefail
rev=536ec62f5ee977c4db36b164a5c74ddce23c762e
audit=$(mktemp -d build/unity-audit.XXXXXXXX)
gh api "repos/rive-app/rive-unity/git/trees/$rev?recursive=1" > "$audit/tree.json"
curl -fsSL "https://codeload.github.com/rive-app/rive-unity/tar.gz/$rev" |
  tar -xz -C "$audit" --strip-components=1 --exclude='*/Libraries/*' --exclude='*.riv' --exclude='*.png'
shasum -a 256 -c SHA256SUMS
cmp "$audit/.rive_head" deps/runtime/.rive_head
nm_android=${ANDROID_HOME:-$HOME/Library/Android/sdk}/ndk/28.2.13676358/toolchains/llvm/prebuilt/darwin-x86_64/bin/llvm-nm
"$nm_android" -Dj --defined-only deps/librive.so > "$audit/android.names"
xcrun nm -gjU -arch arm64 deps/rive.device.a > "$audit/ios.names" 2> "$audit/nm.log"
python3 - "$audit" <<'PY'
from collections import Counter
from pathlib import Path
import hashlib, json, re, sys
root = Path(sys.argv[1])
tree = json.loads((root / 'tree.json').read_text())
assert not tree['truncated']
counts, names = Counter(), set()
for entry in tree['tree']:
    path = entry['path']
    if not path.endswith('.cs'):
        continue
    data = (root / path).read_bytes()
    assert hashlib.sha1(b'blob %d\0' % len(data) + data).hexdigest() == entry['sha'], path
    counts['/'.join(path.split('/')[:2])] += 1
    if path.startswith('package/Runtime/'):
        text = re.sub(r'//[^\n]*|/\*.*?\*/', '', data.decode(), flags=re.S)
        names.update(re.findall(r'\bextern\s+\S+\s+(\w+)\s*\(', text))
print(counts, len(names))
for platform in ('android', 'ios'):
    symbols = (root / (platform + '.names')).read_text().splitlines()
    exported = {s[1:] if platform == 'ios' and s.startswith('_') else s for s in symbols}
    print(platform, len(names & exported), 'missing:', sorted(names - exported))
PY
```

[unity]: https://github.com/rive-app/rive-unity/tree/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime
[runtime]: https://github.com/rive-app/rive-runtime/tree/d3a30b84d72cb40da768504f835a9514f287bc18
[host]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/Shared/TestAssetLoadingManager.cs#L31-L111
[file]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/RiveFile.cs#L137-L285
[loader]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/FileLoader.cs
[widget]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/Widgets/RiveWidget.cs#L833-L1155
[helper]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Helpers/ArtboardLoadHelper.cs#L102-L240
[panel]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/Panels/RivePanel.cs
[native]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/RiveNative.cs#L107-L115
[queue]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/RenderQueue.cs
[factory]: https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/include/rive/file.hpp#L740
[instance]: https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/src/file.cpp#L2160-L2169
[clone]: https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/include/rive/artboard.hpp#L1365-L1378
[flush]: https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/renderer/include/rive/renderer/render_context.hpp#L281-L285
[options]: https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/include/rive/file.hpp#L75-L101
[importer]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Editor/AssetImporter.cs
[fallback]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/FallbackFileAssetLoader.cs
[board]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Artboard.cs
[machine]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/StateMachine.cs
[vm]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/DataBinding/ViewModelInstance.cs
[hub]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/DataBinding/Helpers/PropertyCallbacksHub.cs
[events]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/ReportedEvent.cs
[orchestrator]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Helpers/Orchestrator.cs#L181-L283
[simple]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/RenderTargetStategies/SimpleRenderTargetStrategy.cs
[pool]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/RenderTargetStategies/PooledRenderTargetStrategy.cs
[atlas]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/RenderTargetStategies/AtlasRenderTargetStrategy.cs
[batch]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/RenderTargetStategies/AtlasRenderTargetStrategy.cs#L534-L590
[fit]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Fit.cs
[ray]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/HitTesting/PanelRaycaster.cs
[audio]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Public/Audio/AudioProvider.cs
[cleanup]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Runtime/Components/Helpers/RendererCleanupHelper.cs#L141-L171
[editor]: https://github.com/rive-app/rive-unity/tree/536ec62f5ee977c4db36b164a5c74ddce23c762e/package/Editor
[filetests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Core/RiveFileTests.cs#L327-L789
[cleantests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/RendererCleanupHelperTests.cs
[reloadtests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/OrchestratorLifecycleTests.cs
[paneltests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/RivePanelTests.cs
[raytests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/PanelRaycasterTests.cs
[widgettests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/RiveWidgetTests.cs
[goldens]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/Goldens/RivePanelGoldenTests.cs
[simpletests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/SimpleRenderTargetStrategyTests.cs
[pooltests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/PooledRenderTargetStrategyTests.cs
[atlastests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/AtlasRenderTargetStrategyTests.cs
[oobtests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/OutOfBandAssetTests.cs
[bindingtests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/DataBindingTests.cs
[audiotests]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/tests/package/PlayModeTests/Components/AudioProviderTests.cs
[workflows]: https://github.com/rive-app/rive-unity/tree/536ec62f5ee977c4db36b164a5c74ddce23c762e/.github/workflows
[license]: https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/LICENSE
