# Rive Atlas 实机记录

## 共用 Vulkan 提交锁与 ABI 选项修订 fd64bbaa

本机证据目录为 `build/locked/`。下文 693956e7、452f8058 及更早记录使用旧模板或旧编译参数，不能用当前脚本直接校验旧日志。

```text
fd64bbaaa5be78aeef35785bf91c60382ffd74494aa135139a77333fdc6d31ff  src/atlas.cpp
06cc2ef54d9d3496d65824c0bed3bc67c84a56760b8dbee63ef5369260360be2  example/stage.gd
3dcf90e114c88c0489bd64757c8495373028babdd0b17746b2ba759c25440ecd  android/godot-4.8.patch
d76a8c16173b25c9dfee4798ff4fe100bb49b70817a21947994126f3f430a70f  APK 内定制 libgodot_android.so
da431ed854d6d61ca821ea5c4a44a5f3e813949d6255e02069b82dd018cec6a1  APK 内验收版 libriveatlas.so
ae43a2d28fc622f32327465e94968baf53594c64299d5709d7bc997d0a6f58ce  APK 内评分版 libriveatlas.so
```

`bash scripts/engine.sh` 后沿用下方验证层配置及 `scripts/record_android.py`。Android 每轮在后台线程创建 32 个带初值的 256 KiB 存储缓冲区，同时在渲染线程推进图集。主线程等待上传任务返回，逐个回读首字节、核对序号并释放。50 轮共 1,600 次上传，合计 400 MiB。调度不能保证两次提交恰好重叠；同步依据是引擎真实队列共用 `submit_mutex`。NDK `llvm-nm -D` 确认插件导入 `rive_godot_vk_submit_v1`，没有直接导入 `vkQueueSubmit` 或 `vkQueueWaitIdle`。将最终补丁重新应用到原始六个文件，与构建用源码逐字节一致。

首次定制模板 PID 5634（`vvl`）50 轮通过，仍报 `VK_KHR_spirv_1_4` 依赖问题。随后在模板同时请求 `VK_KHR_shader_float_controls`。本机不启用 Swappy，不能将旧模板呈现信号量问题的消失归因于共用锁。

最终模板 OPPO PID 7683（`verified`，`notices.apk`）50 轮通过，Native Heap 214944 → 213712 KiB，Graphics 15312 → 15312 KiB。确认加载 Khronos 验证层、Core Checks、Thread Safety，未见 Vulkan 验证错误。与首次模板六张 PNG 逐字节相同。启动时仍有找不到 `project.binary` 的提示，宿主随后读取文本 `project.godot`。已删除样例私有 `vk_layer_settings.txt`。未用最终普通包单独跑 50 轮；无验证层性能见 PERFORMANCE.md。

iPhone Metal API Validation PID 22193（`ios`）中途锁屏，解锁后原进程完成 50 轮，footprint 393810 → 397474 KiB。没有 Metal 校验错误。此包早于 Android 上传用例，使用 `4fb267f0` 版 `stage.gd`，已按原脚本快照校验，后五张图与 693956e7 验证层结果相同。控制台末尾 signal 9 对应换装评分样例。

iPhone 最终普通包 PID 22238（`ordinary`）50 轮通过，footprint 410082 → 406978 KiB，六张图与 693956e7 普通版相同。PASS 后日志另有 `tap 2 true`，没有记录输入来源。换回无诊断评分样例 PID 22249，未对新版 iOS 评分包重做手指点击验证。

OPPO 无诊断评分包 PID 10136（`stars`），2400×1080 横屏，`adb -s $ANDROID_SERIAL shell input tap X 530`。空白和按整屏居中估算的左边缘坐标 898、1502、1049、1351 均未触发。按实际截图中的星心 952、1556、1103、1405 点击，分别收到一次 Star 1、5、2、4；初始、空白和四次评分截图与 `build/cancel/official` 完全相同。iOS App 与 Android APK 内 `THIRD_PARTY_NOTICES.txt` 逐字节一致，摘要 `194581ba…`。

## 复审后修订版 693956e7

```text
693956e72f5e1300af82b5b9712f1621f19f297aedb4e7597bf4b8c2da2f3a58  src/atlas.cpp
4fb267f0c906442a4f88022e126b96c4d7a0cd5021c37b87169acb5fe0f79ad0  example/stage.gd
8493fe344d94e6614160070a4926864feeac6ac00d20d05e950b285cc7db1057  example/addons/rive/rive_control.gd
a9af1c7860fff2832ab3dc2c0c7b7898a6082e80774990bde3d07df54b3a47f8  APK 内验收版 libriveatlas.so
b3a5addf1b2eec6ac6b8e7d08b907099eafad8de216e0c1085370ca06f081b9a  APK 内评分版 libriveatlas.so
```

OPPO 普通 PID 31516、Vulkan 验证层 PID 548 各 50 轮通过。第 5 → 50 轮 Native Heap 分别 −3428、−1492 KiB，Graphics 均 +4 KiB。两组六张 PNG 完全一致，验证层仅有旧版空宿主复现的扩展依赖和呈现信号量两条错误。报告、截图、`check.log` 在 `build/cancel/{regular,vvl}`。已移除验证配置并装回无诊断评分包，PID 1585，`build/cancel/official` 下六张截图与复审基线一致，触摸恰好回传 1、5、2、4。旧版 `build/input/{ui,vvl}/check.log` 由对应源码快照离线复算。

`rating.riv` 在按下时已把 rating 写成 4，随即取消也会收到 Star（OPPO PID 31197，`build/cancel/no_up`）。取消不会撤销已经执行的动作。需要允许用户滑走取消的按钮，请在 Rive 内使用 click 监听器。

默认样例改用 Runtime 的 `click_event.riv` 验证取消。按下、取消、迟到的松开不产生事件；同坐标省略取消会收到一次点击。实机在 Godot 内注入触摸，依次覆盖隐藏、移出场景树、失焦通知、系统取消标志和 `control.reset_actor()`。每次都拒绝迟到的松开，随后的正常点击只触发第二个实例一次。失焦和系统取消是合成事件，未测真实 OS 中断。

另用同版库在第一条评分回调中清空宿主的最后一个引用，两条事件均送达，下一帧计数为零。省略取消和释放探针见 PID 32462，`build/cancel/probe-console.log`。此探针、旧版 `build/inputs-extra` 和性能实验只有本机文件，未纳入 Git；默认取消回归和评分样例可按 README 从源码重建。

iPhone 16 默认包 `build/Atlas.app` 三次启动各 50 轮通过。Metal API Validation PID 22109、普通 PID 22111 和 22112 的 footprint 分别为 419634 → 397250、386898 → 408178、389090 → 389954 KiB，均未超过 32 MiB 增长上限。两次普通运行六张图逐字节相同。验证层首张图约 4.51% 像素有差异，最大通道差 2/255，其余五张相同。验证层日志未见 Metal API 错误。本机 `bash build/cancel/run-ios.sh` 从已启动的验证层进程开始，逐次执行 `bash scripts/check.sh ios $IOS_UDID build/cancel/iosN`（N 为 1、2、3）。对应目录保留报告、控制台、PNG 和校验日志。

压力测试后运行本机 `bash build/cancel/verify-ios.sh stars`，PID 22124。测试脚本继承 `rating.gd`，通过 `Viewport.push_input` 发送合成触摸。点空白无事件，依次点 1、5、2、4，每次恰好回传一个对应数值的 Star，Godot 文字同步。见 `build/cancel/stars/results`。未验证 iOS 手指到系统输入的链路。最后 `bash build/cancel/verify-ios.sh official` 安装并启动无诊断评分包 `build/cancel/official/Atlas.app`，PID 22127。

iOS 静态链接可能合并同名内联定义，C++17 仅解决已知字符串默认值问题。事件自定义属性只验证了数字，未验证字符串、布尔和颜色的读取；枚举绑定也未验证。这些路径依赖头文件与库的布局匹配。

## 复审基线 452f8058：Android 已跑通，iOS 仅构建和验签

本轮标识如下。编译参数会影响行为，不能仅凭 C++ 源码摘要判定二进制相同。

```text
452f80584e434b14c7e0389d285d2e1e794547a8d61328898f96f02b1c112aa9  src/atlas.cpp
56230e2d50dc6471c4ee808c1c6e587f0eaa81a46430fdecf6ff918a42bc8485  example/stage.gd
4a748f9ebcb60b8804796eb6a723f443478598efe66365ac7914a0b0d90d203c  example/addons/rive/rive_control.gd
377fd233ac667fef97105f820f1134afb08a66569e66653e33e0129a20023023  APK 内验收版 libriveatlas.so
daeb0519ae99bdf61895e511da5642ac2269e3a055749ad297a6ca3165aed2b3  APK 内评分版 libriveatlas.so（无诊断接口）
```

OPPO 最初在按名查找不存在的画板时崩溃，见 `build/input/final1/crash.log`。Unity 库在 `File::artboard` 内初始化 `ComponentBase::name()::defaultValue`，写入地址对应插件导出的只读同名弱符号。Android 加入链接导出表后，同样的名字查询不再崩溃。构建强制检查只导出 `rive_atlas_init`。iOS 静态合并也曾出现 `__TEXT,__const` 默认值和独立初始化 guard，改用 C++17 后 `nm -m ... | c++filt` 显示二者都在 `__DATA,__data`。这项检查没有证明全部 ABI 一致。

OPPO PID 25555，`build/input/ui/`。默认场景在进出测试前先跑三个官方文件：`rating.riv` 按名称打开同图集两个 256 像素实例，一个写入 2，另一个按下并松开第四颗星，收到且仅收到 `[0, Star, 2]`、`[1, Star, 4]`；`light_switch.riv` 两个开关置关，仅重置第二个，读取关、开；`drag_event.riv` 写入第一个实例的 `isClicked`，第二个仍为 false，拒绝缺失路径。第 2 个实例接收按下、两次移动和取消，未断言拖动位移。接着 50 轮全部通过，Native Heap 149732 → 144460 KiB，Graphics 7012 → 7016 KiB。六张 PNG 与旧版 symmetric 逐字节一致。此包还包含未使用的评分脚本，后续分开打包，默认场景和原生库不变。

OPPO PID 27357，`build/input/vvl/`，分包后启用 Vulkan 验证层及 Thread Safety 再跑 50 轮。Native Heap 218308 → 215556 KiB，Graphics 7012 → 7016 KiB，六张 PNG 与普通版完全相同。两条报错仍是下文空宿主也能复现的设备扩展依赖和呈现信号量复用。没有 01762、图像布局或线程冲突报错。测试后已删除样例私有验证配置。

OPPO PID 29008，`build/inputs-extra/`。用同版原生库和锁定的 Runtime 测试文件跑额外探针。`state_machine_triggers` 的 `Trigger 1` 只让第一个实例出现 Timeline 1；`data_binding_test` 的 artboard-1 在推进后读到宽度 203.25、文字“Rive 中文”、RGBA 03c71283、orient=true，另一个实例保留 100、bound text、红色和 false。`data_binding_test_triggers` 接受绑定触发器，`focus_traversal` 接受 Tab 按下和松开、拒绝普通文字，`scroll_test` 中心滚动返回 1。只检查接口返回和读值，未验证文字排版、滚动距离或触发器的所有后续动画。

OPPO PID 29697，`build/input/official/`，不含诊断接口。用 `RIVE_SAMPLE=rating bash scripts/android.sh --offline` 构建，按下文安装后运行 `adb -s "$ANDROID_SERIAL" shell am start -S -W -n dev.riveatlas.sample/.Atlas`。等待 OnGodotMainLoopStarted 后，用 `adb -s "$ANDROID_SERIAL" shell input tap X 530` 依次点 340、950、1556、1102、1402（本机横屏 2400×1080）。空白前后截图逐字节相同，之后恰好收到 1、5、2、4 四个 Star 事件，五颗星中心像素与屏幕文字吻合。先导轮误把启动画面当成初始状态，已保留在 pilot 下。当前 OPPO 留在评分样例。

`build/Atlas.app` 和 `build/input/official/Atlas.app` 分别为验收、评分开发签名包。iPhone 报 `passcodeRequired: true`，未安装交互版。解锁后按下文命令先检查默认包，再装评分包点星，核对星数和 Godot 文字。没有验证真实多指并发、鼠标、实体键盘、文字编辑和枚举绑定。没有安装编辑器、操作正式应用或发布。

## 原布尔版双端基线（5bb45bc8，非交互版结果）

使用本仓库构建的 `dev.riveatlas.sample`。两端都用 Godot 4.8 官方 release 模板，APK 采用 debug 签名，iOS 用开发签名。`apksigner verify` 和 `codesign --verify --deep --strict` 通过。没有安装编辑器或发布。

| 真机 | 渲染 | 修复版独立启动 | 第 50 轮截图 |
|---|---|---|---|
| OPPO PGAM10，Android 14，Adreno 644 | Vulkan 1.1.128 | 原采样普通两次、验证层一次；对称采样普通一次，各 50 轮后进入交互 | 1200×565，另有 1032² 原始图集 |
| iPhone 16，iOS 27.2.1 | Metal | 对称采样，验证层一次、普通两次，各 50 轮后进入交互 | 1200×553，另有 1032² 原始图集 |

每次启动复用一个 Godot 进程，依次添加和移除 50 个 `School` 子树。每轮先拒绝 0、17、坏字节，再用同一对象成功打开单角色，拒绝重复打开，提交一帧后直接丢弃最后一个引用，检查 RD 纹理失效。随后为 3 个独立实例创建 1032×1032 图集，推进 96 帧，重复关闭。每轮要求会话和上下文计数从 1/1 回到 0/0。第 51 个子树常驻，可点左、中、右切换。

第 5、50 轮均执行相同的五次视口截图和一次图集回读，关闭后留出采样窗口，比较同进程的两次快照。预设上限为 Android Native Heap 和 Graphics 各增长 16 MiB，iOS phys_footprint 增长 32 MiB。计数只跟踪桥直接持有的对象，两点差异不是峰值、长期趋势或零泄漏证明。没有故意在后台线程释放对象，该错误分支按设计会泄漏。

`stage.gd` 检查越界和不存在的输入均返回 false。第 20、44、68 帧分别打开左侧、切到右侧、全部关闭。读取运行时动画名，`BodyisOn` 记 1，`BodyisOff` 记 0，两者须互斥。每轮第 15、39、63、91 帧均为 `000 → 100 → 001 → 000`。退出时实际检查纹理宽高归零、旧 RID 从 RD 注销、关闭后拒绝推进。Godot 4.8 的 `Texture2DRD` 解绑定后仍返回旧 RID 数字，因此用 `RenderingDevice.texture_is_valid` 判断所有权。

第 39 帧用中间角色作对照：按精灵中心裁取 `(-130,-153)` 起的 260×278 区域，对应像素 RGB 绝对差之和取平均。OPPO 为 12.24/0.26。逐格检查第 0、15、39、63、91 帧。第 95 帧后才从 RD 读原图集，检查每格非空、两像素外边及未用格 alpha 全零；读回可能改变布局，随后直接关闭。首帧在 OPPO 可见，但 Godot 跟踪器从 UNDEFINED 开始，首个布局转换允许丢弃已有内容，不能由该机结果保证其他 GPU 首帧有效。

## OPPO 对称采样后 Graphics 增量从 4168 降到 4 KiB

前三次仅第 50 轮截图和回读。第四次保持 `libriveatlas.so` 逐字节相同，第 5 轮也截图和回读。Graphics 为 7012 → 7016 KiB，Native Heap 为 151840 → 146920 KiB。结果支持原差值来自首次回读与截图的开销，未见第 5 至 50 轮间再多留一块图集。没有单独追踪分配器。`symmetric/early/` 保留第 5 轮文件，六张 PNG 与第 50 轮及前三次启动逐字节相同。

原始输出在 `build/review/<目录>/`，含 `console.log`、`atlas.txt`、`5.mem`、`50.mem` 和 PNG。下表是第 50 轮相对第 5 轮的增量。

| 目录 | PID | Native Heap (KiB) | Graphics (KiB) |
|---|---:|---:|---:|
| android1 | 8564 | +5272 | +4168 |
| android2 | 9487 | +1932 | +4168 |
| vvl | 10637 | +9200 | +4168 |
| symmetric | 14313 | −4920 | +4 |

`vvl/console.log` 明确列出 `Loaded layer VK_LAYER_KHRONOS_validation`、Core Checks 和 Thread Safety。到 PASS 未见图像视图 01762、布局或线程冲突错误。**整个宿主仍有两条验证错误**：创建设备时 `VK_KHR_spirv_1_4` 缺 `VK_KHR_shader_float_controls`（01387），以及呈现用二进制信号量可能过早复用。桥使用现有设备，提交不带信号量。用同包名、同模板和验证层、同 project.godot，移除两个 Rive 库和扩展，仅留空 Node2D 场景复测，PID 12147 也出现这两类错误（`control/console.log`，设备一次、信号量两次）。这不能证明其他负载下队列安全。对照后已移除样例私有验证配置，装回普通样例。

## iPhone 两次普通启动的六张 PNG 完全一致

同版独立样例已在两台设备通过复核，仅适用于 README 所列隔离条件。以下三次 `check.sh` 都通过，`build/review/ios1` 至 `ios3` 保留 PID、日志、报告和图片。iOS 的 Godot release 模板未把进度打印到控制台，以应用容器中 `Documents/atlas.txt` 的 `PASS interactive` 为准。第一次检查取早了，等同一 PID 写完 PASS 后重新取证。

| 目录 | PID | Metal 队列 | 第 5 → 50 轮 footprint (KiB) | 增量 (KiB) |
|---|---:|---|---|---:|
| ios1 | 22061 | MTLDebugCommandQueue | 402738 → 411346 | +8608 |
| ios2 | 22069 | AGXG17FamilyCommandQueue | 409586 → 390674 | −18912 |
| ios3 | 22072 | AGXG17FamilyCommandQueue | 391762 → 389698 | −2064 |

`ios1/console.log` 确认 Metal API Validation Enabled，未见 Metal 校验错误。每轮坏字节探针会打印一次 Bad header。使用 `--terminate-existing` 重启时前一个控制台末尾会记录 signal 9。三次的第 15、39、63、91 帧和 tiles 逐字节相同。普通两次首帧也逐字节相同（SHA-256 `201504a8…`），仅带校验那次不同（`7c015748…`）：三只都完整，2.06% 像素有差异，每通道最大差 2/255，原因未确定。详见 `ios2/cmp.log` 和 `ios3/cmp.log`。

三次启动各有一次 `NSMapGet` 空表提示。另用同一宿主去掉扩展列表、Rive framework、脚本和素材，仅保留空 Node2D 场景，PID 22078 同样出现该提示，见 `build/review/control/ios.log`。无需加载桥即可复现。另见 [压力测试与触摸实验](PERFORMANCE.md)，不扩大本次验收范围。

## 重跑

在 PATH 里的 Python 3 环境安装 Pillow（实测 13.0.0）。`scripts/check.sh` 还会调用 `scripts/pixels.py`，检查三格均可见、初始姿态一致、左侧单独响应和右侧切换。测试反例：用第 15 帧冒充第 39 帧时检查失败。回到 Off 不会把动画时间归零，不要求第 91 帧三格同像素。

按 [README](README.md) 构建，只在授权设备执行。下列 `ANDROID_SERIAL` 和 `IOS_UDID` 由操作者明确设置。本次使用 OPPO `$ANDROID_SERIAL`、iPhone `$IOS_UDID`。

```bash
adb -s "$ANDROID_SERIAL" install -r build/apk/outputs/apk/debug/Atlas-debug.apk
python3 scripts/record_android.py "$ANDROID_SERIAL" build/repeat/android1
python3 scripts/record_android.py "$ANDROID_SERIAL" build/repeat/android2
for f in atlas{0,15,39,63,91}.png tiles.png; do cmp build/repeat/android{1,2}/"$f"; done

# 在 APK 内显式启用验证层，无需修改手机全局设置。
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
# 另一终端在同一进程 PASS interactive 后执行。普通两次去掉 -e 及其参数，输出换成 ios2、ios3。
bash scripts/check.sh ios "$IOS_UDID" build/review/ios1
for f in atlas{0,15,39,63,91}.png tiles.png; do cmp build/review/ios{2,3}/"$f"; done
```

`check.sh` 核对本地 C++ 源码哈希、包内 `stage.gd` 与本地脚本的 SHA-256、当前进程 PID。前三次旧报告缺脚本哈希，新检查拒绝了 PID 正确的 `android1` 旧报告。用错误 PID、空图集、非透明边、左右互换、重复第 15 帧代替第 39 帧的反例均被拒绝。原始输出与签名包不进 Git。以下 SHA-256 标识本机构建，不要求新签名值相同：

```text
5bb45bc8e45daf8433d0b48e46645453e33a25924766c145adc5517a009a60fd  src/atlas.cpp
ec4b43fb396dce5663c681add753daa8e93d2a84286c929721fcdab9ba870469  regular.apk
35ceb508ceda568b0616e6c664eedcf28a51e5a5d74f56922b755fbf0b868ec1  APK with Vulkan validation
2d135c7751caee57110793fb9330ca5c96cd38eca24996f332e25cc8853c6ab4  example/stage.gd (symmetric)
fefe3a4da30909ab6bb4bb60e16ab8c4a1b19eb570aa7fc66cd7578748e527e5  symmetric/sample.apk
b58b5d64bed1b48e7f07f3b9387f674015b6b3c9eac89db98a14f5b95f70908b  Atlas.pck (symmetric)
37e54972b412231bf38abcd7ea1239e6bb00fbe012b89910b263c14a8469bb76  android/atlas39.png
```

Android 启动日志报告 `project.binary` 读取错误 19 和 `xr/shaders/enabled` 未设置；此宿主只打入文本 `project.godot`，引擎回退后正常运行。未测原生宿主卸载重建、挂起恢复、设备丢失、长期内存趋势、其他 GPU、桌面或模拟器。RID 注销不能证明整进程零泄漏。性能见 PERFORMANCE，许可和 ABI 问题见 README。
