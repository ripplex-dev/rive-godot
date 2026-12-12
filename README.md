# Rive Atlas for Godot 4.8

独立的移动端 GDExtension。把一份自包含的 `.riv` 加载一次，给每个角色创建独立的默认画板实例和第一个状态机。所有角色每帧共用一次 Rive flush，直接写入 Godot 的一张 `Texture2DRD`。仅支持 ARM64 真机：Android Vulkan 和 iOS Metal。无需 Unity 编辑器或其他游戏工程。

## 如何接入

Android 首次构建或更新补丁时先运行 `bash scripts/engine.sh`，然后运行 `bash scripts/android.sh`，使用生成的 `build/godot.aar` 替代官方 AAR。单独构建插件运行 `bash scripts/plugin.sh android` 或 `bash scripts/plugin.sh ios`，依赖见下文。复制构建后的 `example/addons/rive/` 到项目的 `res://addons/rive/`。样例用显式扩展列表和原生宿主打包，未验证 Godot 编辑器自动导出。Android 在 `lib/arm64-v8a` 放两份插件 `.so`；iOS 将动态库包装成签名的 `Frameworks/riveatlas.framework/riveatlas`，避免与 Godot 静态依赖重名。

参考 [school.gd](example/school.gd)。按 [project.godot](example/project.godot) 使用 mobile 渲染器、指定驱动和 `driver/threads/thread_model=1`。创建、调用、关闭和最后一次释放都要在 Godot 渲染线程上进行；此模式下主线程满足条件。不要把对象交给后台任务。

**Android 必须配套使用定制模板。** [引擎补丁](android/godot-4.8.patch) 为 Godot 4.8 增加原生入口 `rive_godot_vk_submit_v1`。引擎检查渲染线程和主队列，在实际队列的 `submit_mutex` 内提交命令，或在命令和栅栏同时为空时等待队列空闲。Godot 的后台上传、呈现和 Rive 使用同一真实队列时由同一把锁保护。官方模板缺此符号，插件不会回退到无锁提交。其他直接调用 Vulkan 的扩展也须自行遵守队列同步规则。此锁不处理图像布局或资源生命周期。

引擎脚本校验 4.8-stable 源码包，使用 NDK 28.2.13676358 代替上游默认的 29，构建 ARM64 `template_release`，未启用 AccessKit 和 Swappy。样例只替换官方 AAR 的 JNI 库，保留 Java 宿主。依赖这些功能的产品需另行集成并复测。iOS 仍使用官方模板。

```gdscript
var atlas := RiveAtlas.new()
var texture := atlas.open(FileAccess.get_file_as_bytes("res://jellyfish_test.riv"), 3)
if texture:
    sprite.texture = texture
    sprite.region_enabled = true
    sprite.region_rect = atlas.region(0)
    atlas.set_bool(0, "BodyisHover", true)
```

- `open(bytes, count, artboard="", state_machine="", background=false, tile_size=512)` 接受 1 至 16 个同源实例。空名称选择默认画板和首个状态机。失败返回 null；再次打开前要 `close()`。只用可信文件。每格边长 64 至 512，四边各留 2 像素。默认去掉画板自身底色，保留子形状绘制。Sprite2D 使用预乘透明混合。
- `reset_actor(index)` 在原格内重建单个实例，保留文件、纹理和其他角色。用控件时调用 `control.reset_actor()`，由控件先取消手势、丢弃旧触点的松开，再重置实例。自定义宿主需自行结束手势。下一次 `advance` 才刷新画面。重置会清掉该实例的输入、绑定和未派发事件，不适合替代正常的动画过渡。
- 下标从 0 开始。`set_bool(index, name, value)` 在输入不存在或下标越界时返回 false。`animations(index)` 读取当前播放的动画名，可能包含多层，并非输入值或状态节点名。
- 每帧只调一次 `advance(seconds)`，允许 0 至 1 秒。首帧采样前先推进。GPU 提交失败会关闭会话。两端借用 Godot 队列，用三个命令槽，完成后才复用；Vulkan 在交还图集前切回片元采样布局。仅按普通 Sprite2D 只读采样使用，别写入或手动释放 RID。
- 会话打开期间不得对图集调用 `get_image()` 或 `texture_get_data()`，回读会改变 Vulkan 布局。验收脚本只在最后一次绘制完成后回读图集，随即关闭，绝不再推进或采样这张图集。
- 退出时先解除所有精灵对图集的引用，再 `close()`。它等待已提交的工作，释放角色、文件、渲染目标、上下文和 RD 纹理，可重复调用。Vulkan 关闭时会等待共享队列空闲。旧纹理不能再用。若在错误线程释放最后一个引用，析构会报错并故意泄漏未关闭的会话，避免跨线程销毁 GPU 资源。

## 用 Rive 做交互界面

`RIVE_SAMPLE=rating bash scripts/android.sh` 或设置开发签名环境后 `RIVE_SAMPLE=rating bash scripts/ios.sh`，会构建 [官方五星评分](https://github.com/rive-app/rive-flutter/blob/05f78c2a83f83378245e804bc5d0ec489f6f0fd4/example/lib/examples/events.dart) 的 Godot 版。看 [rating.gd](example/rating.gd)：给 `rive_control.gd` 的实例设置大小、调用 `attach(atlas, texture, index)`、连接 `atlas.rive_event`。星形命中和动效由 Rive 执行，Godot 只根据 `Star` 事件里的 `rating` 更新文字。多个控件共享图集时，由宿主统一推进一次，退出前逐个 `detach()` 再关闭。

- 控件居中显示正方形格子，接收格内输入，外侧留白透传。支持触摸 ID、鼠标悬停与按键、拖动、滚轮、平移和键盘焦点。应用失焦、暂停、控件隐藏或移出时取消未完成的手势。不要同时再把同一触摸模拟成第二路鼠标输入。
- 自定义宿主用 `pointer(index, phase, point, id=0, button=0, time=0)`，阶段为 `down/move/up/exit/cancel`；`point` 以格子左上角为原点，单位为格内像素，不含图集偏移。插件反算居中 contain；拖出后仍须转发移动和结束。鼠标 ID 0，触摸从 1 起，主、次、中键分别为 0、1、2。`hit_test(index, point)` 查询监听区域，`scroll(index, point, delta, time)` 传内容移动距离和秒数。`key_input` 用 Rive 键码和修饰位，`text_input` 传已提交的文本。
- `set_number`、`set_bool`、`fire` 操作状态机输入，`input_value` 读布尔或数字。每个实例自动绑定独立的默认 View Model；`read_property(index, path)`、`write_property(index, path, value)` 支持布尔、数字、字符串、枚举名和 Godot Color，`fire_property` 触发绑定。路径使用 Rive 的 `/` 分隔。读取失败为 null，写入失败为 false。
- `rive_event(index, name, properties, delay)` 回传事件名、数值/文字/布尔/颜色自定义属性和原始延迟秒数。推进前复制已有报告，提交后同步发信号，因此推进中产生的事件需下一次推进才能收到。延迟由宿主决定如何处理。不会自动打开 URL。输入写入成功不代表过渡完成，参见 [性能记录](PERFORMANCE.md)。

这不是 Rive 编辑器全部功能的兼容承诺。尚无系统软键盘与 IME 组合输入、无障碍语义树、列表/图片/画板绑定替换、外部资源加载、专用音频或脚本宿主接口。每个图集只选一组画板与状态机，不支持运行中响应式重排。验证范围见 [实机记录](VALIDATION.md)。

## 固定输入与构建

绑定使用 godot-cpp 自带的 Godot 4.5-stable 单精度 API。Android 构建后执行 `python3 scripts/api.py`，脚本调用官方 4.8 `--headless --dump-extension-api`，对照实际参与构建的 `build/android/gdextension/extension_api.json`。桥直接调用的 RenderingServer、RenderingDevice、RDTextureFormat、Texture2DRD 共 12 个方法（原 11 个加 `add_shareable_format`）的哈希和 14 个枚举值一致。未验证其他 API，插件最低运行版本仍设为 4.8。

实测 macOS arm64，Xcode 27.2 (27B52)，Python 3.13、SCons 4.11.1，Godot 4.8-stable 官方版 `6b1d9928d` 安装在 `/Applications/Godot.app`。Android 使用 SDK 37、NDK 28.2.13676358、JBR 25.0.4、Gradle 9.8.2、AGP 9.4.1、Kotlin 2.4.21。将 `scons`、`gradle`、`adb` 加入 PATH。脚本默认使用 Android Studio 的 JBR 和 `~/Library/Android/sdk`，可设置 `JAVA_HOME`、`ANDROID_HOME`。不要求签名产物逐字节重现。

从 [Godot 官方发行页](https://github.com/godotengine/godot/releases/tag/4.8-stable) 下载 `Godot_v4.8-stable_export_templates.tpz`，放入 `deps/`。以下在干净仓库根目录用 Bash 执行。Git 提交锁定源码，`SHA256SUMS` 校验实际使用的模板、二进制和样例。更换绑定或 profile 时先移走本地 `build/`。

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
bash scripts/engine.sh
bash scripts/android.sh
PROFILE=/absolute/path/to/development.mobileprovision IDENTITY='Apple Development: …' bash scripts/ios.sh
```

`scripts/plugin.sh` 从 godot-cpp `e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77` 分平台导出和编译绑定。首次 Gradle 解析需联网，之后可加 `--offline`。iOS 需要本机钥匙串中的开发身份和覆盖 `dev.riveatlas.sample` 及测试机的开发描述文件。Android 使用本机 debug 签名。脚本不安装、不上传；不要把证书、模板、第三方库、`.riv` 或产物加入 Git。验证见 [实机记录](VALIDATION.md)。

## 发布前仍需解决

`live_counts()`、`footprint_kib()`、`source_hash()` 和 Metal 队列输出仅在验收样例启用。单独运行 `scripts/plugin.sh` 或构建评分样例默认不含测试钩子。构建会覆盖同一插件输出目录，复制前重新执行独立插件构建，两平台不要同时打包。`rating.riv` 来自上述 Flutter 示例，`click_event.riv`、`light_switch.riv` 和 `drag_event.riv` 与水母同源，均只供本机测试，未取得单独分发授权。

Unity 包 `0.5.3-canary.326` 的 [`.rive_head`](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/.rive_head) 和 [Runtime 的 `.rive_head`](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/.rive_head) 均为 `2366806afac27823232c8f638df632142aea2565`。两个公开仓库的提交号不能直接比较。构建会校验两份标记、库摘要、Runtime 源码及两端的文本、布局、Luau、外部音频符号。`Artboard::audioEngine()` 对应 `EXTERNAL_RIVE_AUDIO_ENGINE`，影响 `m_audioEngine`；`File::makeScriptingVM()` 对应 `WITH_RIVE_SCRIPTING_LUAU`，影响 `m_scriptedInterpolatorsInitialized`。其余音频宏按同版 `premake5_v2.lua` 配套。符号不能证明所有类型布局、编译开关和静态内联定义完全一致，仍需上游构建清单或同源重编做最终确认。

两端样例随包附带 `THIRD_PARTY_NOTICES.txt`，含下列四份顶层许可及 Godot 的 `COPYRIGHT.txt`。独立接入时从 `build/android/` 或 `build/ios/` 取用。它不覆盖所有闭包依赖：例如预编译包可见 Luau、Yoga、SheenBidi 和 miniaudio，仍须核实确切版本和声明要求。不要随产品分发本仓库的验收包或示例素材。

[Godot](https://github.com/godotengine/godot/blob/4.8-stable/LICENSE.txt)、[godot-cpp](https://github.com/godotengine/godot-cpp/blob/e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77/LICENSE.md)、[Rive Runtime](https://github.com/rive-app/rive-runtime/blob/d3a30b84d72cb40da768504f835a9514f287bc18/LICENSE) 和 [Rive Unity](https://github.com/rive-app/rive-unity/blob/536ec62f5ee977c4db36b164a5c74ddce23c762e/LICENSE) 顶层许可均为 MIT。发布前仍须保留版权和许可文本，核对 Unity 预编译库脱离 Unity 分发的适用条款、内含依赖和 Godot 模板的第三方声明。`jellyfish_test.riv` 来自 Runtime 的 `tests/unit_tests/assets/`，未确认作品及其内嵌素材的独立再分发授权。当前只作本地验证，公开分发前换成自有素材或取得授权。仓库自身也未指定对外许可。
