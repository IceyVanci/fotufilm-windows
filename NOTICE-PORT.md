# Changes from upstream

本文件是 Apache License 2.0 第 4(b) 条要求的变更声明：说明本次移植相对上游
[DhaliwalX/fotufilm-engine](https://github.com/DhaliwalX/fotufilm-engine) 修改了哪些文件、为什么。

> 上游代码版权归 MUAStudio Inc.。本移植与 MUAStudio Inc. 无隶属、授权或赞助关系。

## 基线

| 项 | 值 |
|---|---|
| 上游 | `DhaliwalX/fotufilm-engine` tag **v1.20**，commit `87607bf7`（用 tag 标定：上游 `version.env` 仍写 `MARKETING_VERSION=1.14`，未随发布更新） |
| 移植版本 | `1.20.0-w3` |
| 工具链 | Swift 6.2（Windows）、Flutter 3.50.0（Dart 3.14.0）、Halide 22.0.0、MSVC 14.50、Windows SDK 10.0.26100 |

## 规模

相对 v1.20：移植层由 **115 个 overlay 文件**（整文件替换或新增）与 **39 个补丁**（对上游文件的定点改动）构成（另有 `.dart_tool`、`flutter/assets/generated` 等构建期产物，不计入）。

> 1.17 同步时上游改到了 18 个 overlay 文件与 13 个补丁目标（含 `Pipeline/Gpu.h` 的 +103/−26 与 `negative_panel.dart` 的 +252/−13）。这些文件全部以三方合并的方式吸收上游改动后留在原层，没有再移出 overlay；`negative_panel` 等补丁因上游结构与新增中文文案而重建。

本仓库不复制上游代码：改动以 `port/overlay/`（新增与原样保留的文件）与 `port/patches/`（补丁）两种形式保存。

## 一、引擎与平台层（14 个文件）

| 文件 | 改动 |
|---|---|
| `Sources/FotufilmCore/MappedBuffer.swift` | POSIX `mmap`/`pwrite`/`msync` 换成 `CreateFileMappingW`/`MapViewOfFile`/`WriteFile`/`FlushViewOfFile` |
| `Sources/CFotufilmCodecs/Thumbnail.cpp` | 局部变量 `small` 改名（与 `<rpcndr.h>` 的宏冲突） |
| `Sources/FotufilmHalide/FotufilmHalideLinux.cpp` | Windows 兼容层：`LoadLibraryA`/`GetProcAddress`、`vulkan-1.dll`、`_putenv_s`、`NOMINMAX`；新增 `fotufilm_halide_shutdown()` |
| `Sources/FotufilmHalide/FotufilmHalide.cpp`、`FotufilmFilmTileBuild.cpp`、`FotufilmNegativeScan.cpp`、`FotufilmTransport.cpp` | 整体包进 `#if !defined(FOTUFILM_HALIDE_LINUX_AOT)`，避免与 AOT 核重复定义 |
| `Sources/FotufilmHalide/Pipeline/Gpu.h` | 新增 `windows_aot_target(DeviceAPI)`：Windows + X86/64 + AVX2 + Vulkan |
| `Sources/FotufilmHalide/include/FotufilmHalide.h` | 导出 `fotufilm_halide_shutdown` |
| `Sources/FotufilmHost/HostFrames+Windows.swift`（新增） | 印相边框合成：排版与材料沿用 Mac 版的 `PrintFramePlacement`/`PrintFrameConfiguration`，用 8 位或 16 位 RGBA 光栅器绘制纸张、装裱、胶片（齿孔、缺口、边缘文字、DX 条码）、幻灯片卡、载体片基的手工锉边、相纸光泽与反相扫描的片基黑点；字形取系统矢量字（Arial），与 Mac 取 Helvetica 轮廓同为近似 |
| `Sources/FotufilmHost/HostCodecs+Portable.swift`（补丁） | Windows 的编码器在写出前把边框绘制进像素（Mac 版由 ImageIO 编码器负责）；16 位导出按 16 位合成，位深保持 |
| `Sources/FotufilmHost/HostDeveloper.swift`（补丁） | CPU 回退时用 `PlainDevelop` 出「无胶片」，不再要求 GPU |
| `Sources/FotufilmHost/HostPlatform.swift`、`HostPlatform+Windows.swift`（新增） | 平台分派；Windows 走 `HalideGPUDeveloper`，只接线静态图片相关的宿主服务 |
| `Sources/FotufilmHost/HostDeveloper+HalideGPU.swift`、`CInterface.swift` | GPU 路径接线、引擎销毁时释放设备 |
| `Sources/CFotufilmCodecs/Utf8Paths.h`（新增）与 11 个编解码 TU | 让 CRT 的窄字符文件 API 按 UTF-8 解析路径。Windows 用 ANSI 代码页（简体中文是 GBK）读窄文件名，而引擎收到的是 Dart 传来的 UTF-8，中文路径的图片因此打不开；模块加载时把字符区域设为 UTF-8 即可，见第六节 |
| `Package.swift` | vcpkg（`x64-windows-static-md`）与 Halide 探测、AOT 核自动发现、`_USE_MATH_DEFINES` |
| `tools/generate_halide_ios.cpp` | 增加 `--windows-vulkan` 平台，生成 Windows AOT 核 |

## 二、构建与打包工具（新增）

| 文件 | 用途 |
|---|---|
| `tools/generate-halide-aot-windows.ps1` | 生成 52 个 Halide AOT 变体（Vulkan）与共用运行时 |
| `tools/generate-halide-cpu-windows.ps1`、`tools/generate_halide_cpu_windows.cpp` | 生成 CPU 回退核：develop 两套（普通/环状光晕）、print 四套（反相×单色）、plain_float |
| `flutter/tool/prepare.ps1` | 从 `web/src` 与字体源生成 `flutter/assets/generated/`（**构建期产物，不入库**） |
| `packaging/launcher.cpp` 等 | 单文件启动器与压缩打包器（Windows Cabinet LZMS/XPRESS） |
| `scripts/sync-upstream.ps1`、`scripts/build.ps1` | 重放与构建 |
| `port/vcpkg-overlay/libraw/` | 带尼康 HE/HE* 解码器的 libraw 0.22.3 端口（见第九节） |

## 三、Windows 编辑器（新增 18 个文件）

`flutter/windows/` 整棵目录由 `flutter create --platforms=windows` 生成后修改：

- `runner/main.cpp`：启动前的 AVX2 与 Vulkan 预检、窗口标题「Fotufilm 胶片暗房」、默认尺寸 1560×980、未处理异常写入 `%LOCALAPPDATA%\Fotufilm\crash.log`（异常码、出错模块内的偏移、时间）
- `runner/flutter_window.{h,cpp}`：注册 `fotufilm/window` 通道，把编辑器的 `setTitle` 写到系统标题栏（打开的编辑为「照片名 — Fotufilm 胶片暗房」），通道在引擎之前释放
- `runner/runner.exe.manifest`：在 Flutter 模板的 PerMonitorV2 DPI 声明之外加上 `longPathAware`（超过 260 字符的路径；系统层面仍需 `LongPathsEnabled`，便携版不改注册表）
- `runner/Runner.rc`：ProductName 与 FileDescription 为「Fotufilm for Windows (unofficial)」，版本串由构建脚本写入
- 其余为 Flutter 模板文件，逻辑未改

## 四、简体中文本地化（84 个文件）

`flutter/lib/` 下 84 个文件被改写，分两类：

**1. 文案替换** —— 界面字面量换成中文，由 `port/i18n/apply-zh.cjs` 按词表重放。重写器只动展示位置，
引擎会读回去当键的字面量（`c.sliders()` 的分组名、`profileControls()` 的字段表、`grade$band$axis`
的色带／轴名、字形颜色令牌）一律不碰；`port/i18n/check-zh.cjs` 在每次构建前断言这一点。

**2. 代码钩子**（非纯文案）：

- `model/catalogue.dart`：`Catalogue.load()` 后统一本地化控件目录的 `title`/`label`/`name`/`detail`/`hint`；
  `profileControl()` 对胶片自带的菜单再做一次（`unit`、`field`、`id` 等机器标识不动）
- `model/editor.dart`：检查器四个页签的标题
- `ui/inspector/grade_deck.dart`：色带名与轴名保持英文（它们是 `grade$band$axis` 参数键的一部分），只在显示处翻译
- `model/edit_history.dart`：`historyTitle()` 出口统一翻译
- `model/pipeline.dart`：`stageName()` 出口统一翻译
- `app/host_window.dart`：Windows 宿主能力分派
- `ui/workspace/toolbar.dart`：更多选项菜单加入「关于 Fotufilm」入口（macOS 有菜单栏，故仅在无菜单栏处显示）
- `model/document.dart`（补丁）：`PhotoDocument.name` 同时按 `\` 切分路径；Windows 下标题栏、导出文件名与编辑保存名不再带出整条路径

新增文件：

| 文件 | 用途 |
|---|---|
| `flutter/lib/i18n/zh.dart` | 中英对照词表（约 730 条）与 `t()` |
| `flutter/lib/app/host_windows.dart` | 用 `ShellExecuteW` / `SHFileOperationW` 实现打开链接、打开文件、在资源管理器中显示、移到回收站（上游走 macOS 原生通道） |
| `flutter/lib/app/build_info.dart` | 版本与构建日期，构建时写入 |
| `flutter/lib/ui/workspace/about_dialog.dart` | 关于对话框：移植版本、上游版本、构建日期、许可 |
| `flutter/test/catalogue_test.dart` | 控件目录回归测试 |

## 五、其它

- `flutter/pubspec.yaml`：版本号 `1.17.0+1`，环境约束随上游升到 `sdk: ^3.14.0` / `flutter: "3.50.0"` 以上，并加入 `material_ui`
- `flutter/.metadata`：Windows 平台登记；revision 随 3.50.0 更新为 `ab291203`
- `flutter/windows/runner/utils.cpp`：随 Flutter 3.50 模板换成有界版本（CWE-126：`wcsnlen` + `UNICODE_STRING_MAX_CHARS`）
- `flutter/lib/engine/fotufilm_ffi.dart`：Windows 下的 DLL 文件名（`libfotufilm.dll`）

## 六、相对 1.14.0-w1 的变化

- 跟随上游 v1.15：色调曲线置于 Darkroom 标题之上、手机布局、影片格式与颗粒字形、
  阴影细节改用两端缓入缓出的曲线（`Print.h` 与 `PrintDetail.swift` 同步改动，46 个 AOT 核全部重生成）。
- 汉化从"逐文件手改"改为"按展示位置重放"，`t()` 手工钩子取消，改由重写器在改写时就地保护键位置。
- 修正 `ui/inspector/grade_deck.dart`：色带名与轴名上一版被误译成中文，导致 `grade$band$axis`
  参数键失配、调色盘写入无效。现恢复英文键，只在显示处翻译。
- 未接入的宿主服务（视频、插件、更新、社区胶片包）维持上游 `HostPlatform+Windows.swift` 的既有状态。

## 七、1.15.0-w2

- 修复：路径含中文的图片无法打开。`ffc_decode` 及其下层（fopen、LibRaw、libtiff、libheif、OpenEXR）在
  Windows 上用 ANSI 代码页解析窄文件名，而引擎从 Dart 拿到的是 UTF-8，于是中文目录下的照片被报成
  "Could not open"。`Utf8Paths.h` 在编解码模块加载时把 `LC_CTYPE` 设为 UTF-8；只改字符区域，
  数值区域（小数点在 printf 里的写法）保持 C 运行时的原样。
- 实测：同一个 JPEG，ASCII 路径两版都能打开；中文路径在 w1 报错、w2 打开并给出 6000×4000。

## 许可

- 本移植新增/修改的代码：**Apache-2.0**
- 上游代码：**Apache-2.0**，版权归 MUAStudio Inc.
- 47 个胶片配置与编辑器字形：**CC BY-SA 4.0**，版权归 MUAStudio Inc.，**原样分发，未修改**；署名 Fotufilm（[fotufilm.com](https://fotufilm.com)）

完整条款见 `LICENSE`、`NOTICE`、`LICENSING.md`、`THIRD_PARTY_NOTICES.md` 与 `licenses/`。

## 八、1.15.0-w3

打开 RAW 的三处改动，全部在移植层，不动上游的解码参数语义：

- **LibRaw 用 OpenMP 重编**。vcpkg 的 libraw 端口默认关掉 OpenMP（`"default-features": false`），
  原来的静态库一个线程跑去马赛克。改为 `libraw[openmp]:x64-windows-static-md` 后引擎链接 MSVC 的
  OpenMP 运行时，发行包随附 `vcomp140.dll`（208 KB，取自工具链的 VC++ 可再发行目录）。
- **RAW 先解工作副本**。`PortableImageDecoder` 原本只在 Android 上走 `working()`，现在 Windows 同样：
  先按长边 2560 解一份，全尺寸解码留给导出与放大（`decodeLarger`）。`FOTUFILM_RAW_WORKING_EDGE`
  可覆盖这个边长，`0` 表示按原尺寸解码。
- **放宽半尺寸阈值**。`half_size` 原来要求请求边长不超过原生的 1/4，现在 1/2 —— 2560 的预览请求
  在 6024 px 的机器上因此能用四分之一像素的去马赛克，再由既有的缩小步骤降到请求尺寸。

同一张 24 MP ARW（DSC04506.ARW），Ryzen 7 7700，8 核 16 线程，三次取热态最好值：

| 版本 | 全尺寸导入 | 默认导入（工作副本） |
|---|---|---|
| 1.15.0-w2 | 3734 ms | 3734 ms |
| 1.15.0-w3 | **953 ms** | **446 ms** |

JPEG 同场景作对照：约 883–1094 ms，未变。

## 九、1.17.0-w4 —— 尼康 HE/HE* RAW

Windows 版现在能打开尼康“高效率”压缩（HE / HE*）的 NEF：Z 6III、Z 8、Z 9、Z f。机型判断同时
纳入 Z 50II、Z 5II、Z R，解码器不认识的文件会得到明确报错，而不是把压缩数据当无损数据解出乱码。

改动不在上游代码里：vcpkg 的 libraw 0.22.3 对 HE 数据只有一个直接抛异常的桩。移植层新增 overlay
端口 `port/vcpkg-overlay/libraw/`，用 `libraw-nikon-he.patch`（3014 行，取自 LibRaw 202611 快照、
含 11-08 的越界修复）把解码器回移进 0.22.3；补丁只新增一个文件并改动 libraw.h、内部函数声明、
空桩、解码器信息表和机型判断五处，其余 LibRaw 代码不动。

| 项 | 结果 |
|---|---|
| 解码耗时（Z 8 / Z 9，8280×5520，Ryzen 7 7700，16 线程） | 1.06–1.50 s，单线程 3.79 s |
| 解码中间体 | 约 400 MB（45.7 MP），随解码结束释放 |
| 验证样张 | Z 8 HE/HE*/无损、Z 9 HE/HE*、Z f HE/HE*/无损，共 8 个（raw.pixls.us，CC0）全部解码，图像与无损对照一致 |
| 未验证 | Z 6III 无公开样张，未实机验证 |
| 限制 | 只支持 Bayer 型 HE 文件；profile/机型不认识时报 "This Nikon high-efficiency NEF (HE/HE*) could not be decoded" |

以上改动以 LGPL-2.1 / CDDL-1.0 分发（沿用 LibRaw 原许可，移植取 CDDL 1.0 选项），见
`THIRD_PARTY_NOTICES.md`。

同一版还改了两处“没有 Vulkan 时”的提示，都只影响文案：

- `Sources/FotufilmHost/HostEngine.swift`：Windows 下拿不到 Vulkan 设备时，抛
  “No Vulkan device is available, so the engine cannot start.”，不再沿用上游那句会误导人的
  “The Halide engine is not linked into this build.”（引擎其实链进来了，是设备不可用）。
- `flutter/lib/ui/workspace/overlays.dart`：主界面中央在检测不到 Vulkan 时直接显示中文说明，
  与顶部横幅一致，不再把英文引擎报错拼在“引擎无法启动。”后面。

对应补丁：`port/patches/Sources_FotufilmHost_HostEngine.patch`、
`port/patches/flutter_lib_ui_workspace_overlays.patch`。
## 十、1.17.0-w5 —— 没有 Vulkan 也能出图，印相边框补完

### 没有 Vulkan 设备时改用 CPU

原先 Windows 只有 Vulkan 一条路：没有可用设备时引擎拒绝启动。现在多了一套本机编译的 AVX2
CPU 核（`develop_flexible` 的全阶段与环状光晕两套、`print_0..3`、`plain_float`），全部
NoRuntime，与 Vulkan 那套共用同一个运行时；`FotufilmHalideLinux.cpp` 实现便携开发者要的
入口，胶片颗粒 tile 走主机内存。没有设备时引擎直接落到 CPU，主界面顶部常驻提示
「未检测到支持 Vulkan 的显卡，已改用 CPU 出图……」。

| 项 | Vulkan | CPU |
|---|---|---|
| 45 MP（8256×5504）Gold 200 JPEG 导出 | 3.2 s | 17.0 s |
| 打开到首帧预览 | 1012 ms | 536 ms |
| 956×638 预览，Gold 200 | 23 ms | 76 ms（p90 81） |
| 956×638 预览，无胶片 | 16 ms | 8 ms |

CPU 核本身是多线程的：Halide 的 `parallel` 走运行时线程池，实测峰值 15 线程。慢在带宽
而不是线程数——全尺寸每一级中间结果都是 45 MP 的 float32。

### 印相边框

`Sources/FotufilmHost/HostFrames+Windows.swift` 补齐了 Mac 版 `PrintFrameRenderer` 的全部
内容：边缘打印机的文字（系统矢量字，Arial 代 Helvetica，与 Mac 取 Helvetica 轮廓同为近似）、
DX 条码的钟轨与数据轨、反相扫描的片基黑点（线性光抬升、屏遮保白）、RC 相纸的 0.17 mm 光泽、
载体片基的手工锉边（与 Mac 同一套 value noise，逐位一致）、幻灯片卡口的圆角开口。画布是
8/16 位共用的泛型，16 位导出按 16 位合成——16 位 TIFF 不再被压到 8 位。

多边形改为扫描线填充（每行四条子扫描线，两端按像素分解）：手工锉边的路径有一千个顶点，
逐像素点内测试会让 45 MP 的载体边框跑上几分钟。

| 项 | 结果 |
|---|---|
| 45 MP 胶片边框导出（JPEG） | 4.8 s（无边框 3.2 s） |
| 45 MP 胶片边框导出（16 位 TIFF） | 位深 16，ICC Display P3 |
| 45 MP 带边框 16 位导出峰值内存 | 833 MB |
| 验证 | 导出样张逐项检查：KODAK GB 200-7 / 1 / 1A 落位、portra400 的 DX 条码、载体毛边、相纸颗粒 |

### 窗口与提示

窗口标题跟随打开的照片（「照片名 — Fotufilm 胶片暗房」），More 菜单里加了「关于 Fotufilm」。

### 稳定性

- 未处理异常写 `%LOCALAPPDATA%\Fotufilm\crash.log`：异常码、出错模块内的偏移与时间。
- runner 清单声明 `longPathAware`（系统仍需开 `LongPathsEnabled`，便携版不改注册表）。
- 导出的目标文件夹不存在时直接说 “The folder this export was going into does not exist.”，
  不再报成「文件写不进去」。
- 中文、空格、emoji 路径（`F:\Futo\tmp\中文 目录 📷\照片.NEF`）已验证可打开、可导出。

## 十一、更新提示

Windows 上没有安装器，也没有上游 Sparkle 那套更新源，引擎的更新服务在本移植里是关闭的（`capabilities.updates` 为 false），「检查更新」菜单因此不出现。这一节补的是另一件事：直接问 GitHub 仓库有没有新版本，有就在工具栏下显示一条可关闭的提示。

- 启动约三秒后请求一次 `api.github.com/repos/IceyVanci/fotufilm-windows/releases?per_page=10`，之后至少隔一天再问；失败（断网、超时、非 200）什么都不显示，六小时后再试。
- 只认「非草稿、非预发布（除非设置里勾了预发布）、且已上传 win64 exe」的发布；版本按 `主.次.修订-wN` 四段比较，`w` 号也参与，所以 w5 → w6 算更新。
- 提示条可「查看」（打开发布页）或「忽略」（记住该 tag，之后不再提示）。
- 复用上游已有的 `updateChecksAutomatically`（默认开）与 `updateSkipped`；本移植新增 `updateNextCheck`，记录下次可检查的时间。
- 不联网：`FOTUFILM_NO_UPDATE_CHECK=1`；测试用 `FOTUFILM_UPDATE_FEED` 指向假 feed（URL，或本地文件路径）。

新增文件：`flutter/lib/model/update_check.dart`（版本解析与比较、发布筛选、检查节奏与状态）、`flutter/lib/model/update_feed_io.dart` 与 `update_feed_stub.dart`（取回 feed 文本，失败返回空）、`flutter/lib/ui/workspace/update_notice.dart`（提示条）。

补丁：`port/patches/flutter_lib_app_workspace.patch`（挂载提示条）、`port/patches/flutter_lib_model_settings.patch`（新增一个键）。

说明：这一节的功能不在 1.17.0-w5 里，随下一次同步进入构建。

## 十二、1.18.0-w1 —— 打印校色与自动曝光、广色域去钳位

跟随上游 **v1.18**（`10eed5d`，2026-12-03）。上游这一版有五个提交，本移植只取其中三个：打印计时（#366）、广色域与测光（#367）、Digital Reference 与 Portra 400 重标定（#365）。另外两个不作为移植功能，理由见本节末。

### 打印计时（#366）

上游新加 `Sources/FotufilmCore/PrintTiming.swift`（1,737 行，只用 Foundation）与
`WebPrintTimingRequest.swift`；`HostService` 多了 `autoPrintExposure`、`balancePrintNeutral`
两个 host call。C 侧没有改动：`fotufilm_host_call` 一直是按方法名转发，Windows 因此直接可用。

打印面板的 `printAdjustControls` 顶部出现两个按钮：

- **自动曝光**：按介质求解屏幕曝光、放大机纸曝光或电影印片光号，只动打印阶段——相机与胶片的
  曝光、高光、阴影都不改，负片乳剂的趾部与肩部因此保持原样。
- **点选中性点**：在打印上点一处灰或白，用 `balanceNeutral` 解出 CMY 平衡；点到被剪掉的黑或白
  会明确报错而不是硬算。

Esc 取消取样；取样态在切换照片时复位；历史里出现「打印校色」「印片光号」两个步骤名。
这两条求解都在主机的中间语言里算，CPU 回退与 Vulkan 两条渲染路共用同一份代码。

### 广色域与测光（#367）

- `Stages/Exposure.h`、`Stages/Print.h`：`colourfulness` 夹到 [0,1]。广色域下负分量的饱和度不再
  被算成负数，Vibrance 不再把极饱和色压平。
- `Pipeline/Gpu.h`：测光改成**有符号** CIE 亮度（与 `creative_exposure`、`ToneBaseMeasurement`
  一致），交付链**去掉线性钳位**，Display P3 之外的打印青/蓝与无胶片的广色域像素不再先被夹到 P3
  再转 Rec.2020 / ACEScg / ACEScct / DWG。
- `HostDeveloper+HalideGPU.swift` 同步去掉 Vulkan 主机侧的 `max(…, 0)` 地板。

### Digital Reference 与 Portra 400（#365）

`DigitalReferenceReceiver` 在欠曝数档时不再爆白；`Stocks/portra400.json` 按新标定整份重算。
**该胶片的成片会变**，这是上游行为，不是移植偏差。

### AOT 必须重生成

`Stages/*.h` 与 `Pipeline/Gpu.h` 是编进内核的，1.17 的内核集与 1.18 的宿主侧对不上。
本次用同样的脚本重生成到 `F:\Futo\m0\aot-windows-118`（Vulkan 变体集 + CPU 回退集）。

### 两个上游提交只取代码，不取功能

- **#363 Lightroom Classic 插件**：宿主安装器与 `EditorPlugin` 整文件都在 `#if os(macOS)` 内，
  Windows 不编译。Flutter 侧的 `round_trip.dart`、`panel_session.dart`、`panel_controls.dart`
  随上游进树，但在这台机器上不可达：`HostWindow.panelRequest()` 在 Windows runner 上返回
  NotImplemented，隐藏会话永不启动；`roundTrips.of()` 恒为 null。**「导出到 Lightroom Classic」
  与「全部导出到 Lightroom Classic」两个菜单项因此不加入菜单**——它们只会永远灰着。
- **#368 Resolve 的 4K Metal 加速**：Metal 专属。移植只补上它在
  `FotufilmTransport.cpp`、`FotufilmHalideLinux.cpp` 里新增的两个 Metal 空实现，让符号表对齐。

### 汉化

上游新增 23 条界面文案，本次补了其中与本次功能相关的：自动曝光、取消点选、自动曝光/校色的进度
与范围上限提示。`round_trip` 与 `panel_session` 的文案不补——那些路径在 Windows 上不可达。

顺带修掉两个会让重放失效的老问题：

- 汉化器 `apply-zh.cjs` 会把 `for (final (axis, label) in const [('Warmth', '暖度')])` 这类元组的
  **键**也翻成中文，重放后滑块 id 变成 `gradeShadows暖度`，界面静默失效。现在嵌套帧继承「这是键」
  的保护；`check-zh.cjs` 也扩到元组形式，并在违反时以非零码退出。
- `flutter/analysis_options.yaml` 的 `- windows/**` 原先只在工作树里，重放会丢；现已进 overlay。

### 与上游的差异

- **本移植不含 Lightroom 往返**：没有「导出到 Lightroom Classic」，也不处理 `.fotufilmroundtrip` 请求；
  插件对话框仍只讲 Resolve 与 Final Cut（Windows 无宿主）。
- 引擎产生的错误文本仍是英文（`PrintTiming.Error`、RAW 解码、导出目标路径等），与既有行为一致：
  移植只翻译界面字面量，不拦截运行时字符串。
## 十三、1.19.0-w1 —— 负片读数重做、曝光表分档、卷测光

跟随上游 **v1.19**（`38c01b9`，2026-12-09）。上游这一版有 13 个提交、230 个文件、+59955/−710。
本移植取其中与静态图像相关的部分：曝光表按面与亮度分档（#370）、负片读数重做（#374 前后、
#384 收尾）、灰阶按胶片自身（#382）、卷的共享与测量（#380）、Vogel 引擎与浏览器路线的
**不取**理由见本节末。

### 曝光表分档

`Sources/FotufilmHalide/Stages/Exposure.h` 与 `Sampling.h` 的曝光 LUT 从单一表改成
**3 个画面分区 × 11 档亮度**（`kLutDimension = 33`），取样按画面分区与亮度在相邻档之间插值。
`config-layout.json` 与 `aot-variants.json` 未变（仍是 52 个变体），但生成的机器码全变了，
因此 **AOT 核全部重新生成**：36 个 Vulkan 变体 + 一套 CPU 回退核（`aot-windows-119`）。

### 负片读数（reading = 2）

上游把扫描负片的读数换了一代：

- 新增 `Sources/FotufilmCore/NegativeScanDenoise.swift`（密度域的彩色噪点与蓝通道暗部斑块
  滤波，带亮度引导的双边滤波与 5 点中值彩色保护）、`NegativeScanBalance.swift`（平衡模式与
  两点交叉求解）、`ReflectancePriorTable.swift`（RPR2 33×11 反射率先验，缺文件时回落到 RPR1；
  上游仓库里没有 RPR2 那份资源，本移植因此跑在 RPR1 上）、`PlainNegativeScanModel.swift`、
  `ApproximateNegativeScan.swift`（+197）、`ExposureSampler.swift`、`WebSceneLight.swift`。
- 负片面板新增：片基三选（透明片基 / 背光 / 估计）、画面区域、扫描设置（扫描方式、扫描光源、
  光框）、扫描校正（色彩分离、密度强度、杂光）、去噪四个控件、平衡模式、红蓝斜率与
  「清除中性点」、「更新读数」。
- 旧读数保存的编辑仍走旧路径（`reading = 1` 时不读 `model`），面板给出「更新读数」切换。
- 新增通用负片 `generic-c41` / `generic-bw`。

### 灰阶与卷

- 灰阶改按胶片自身的灰阶量，不再一律按数字参考。
- 卷（Roll）：按卷测色平衡，记在卷上；每帧默认用卷的结果，可切回本帧；列表与照片条按卷分组。

### 汉化

新增 154 条界面文案（负片面板、负片可视化图 `negative_visuals.dart` 51 条、卷面板、
设置里的渲染引擎等）。做法上这一版换了路子：**9 个只做汉化的 overlay 文件退役**，交回重写器
生成，中文进词表。上游同时改过这些文件，直接覆盖会丢掉 1.19 的新逻辑（例如
`negatives.dart` +517 行的卷逻辑）。

### 移植侧改动

- overlay 删除 8 个（`negatives`、`settings_dialog`、`roll_panel`、`photo_library_view`、
  `photo_strip`、`photo_grid`、`library_bar`、`strip_menu`），`negative_document` 不再是
  overlay：它的真实改动只有 Windows 路径分隔符处理，改成补丁
  `flutter_lib_model_negative_document.patch`，上游新增的读数辅助函数随之进树。
- 两个补丁（`expose_panel`、`negative_panel`）本来就是纯汉化，删除。
- `photo_library`、`HostEngine`、`HostService+NegativeScan`（诊断日志，新增
  `holder` / `frameLight` / `crop` 三个字段）按 1.19 源码重锚。
- `HostPlatform.swift` 合并：加 `vogelDeveloper` 与 `renderEngines` 列表，Windows 上的标签是
  `Halide (Vulkan)`；Vogel 不存在时选择器只有一项。
- `HostDeveloper+HalideGPU.swift` 取上游版本（密度去噪分支、背光置黑），保留
  `os(Windows)` 这一处移植条件。
- `export_dialog.dart` 合并上游的「导出库里选中的照片」（`files` 参数），保留移植删掉
  「导出到发送方应用」那部分。

### 与上游的差异

- **不含 Vogel 引擎**（#374、#378、#381 等）：它只有 Metal 与 WebGPU 两个后端，
  `film-engine/` 的 GPU 目标在 CMake 里就只在 `APPLE` 或 `EMSCRIPTEN` 下构建。本移植的
  `Package.swift` 因此保持 v1.18 的清单，不声明 `CFilmEngineVogel` 等目标；
  `HostDeveloper+Vogel.swift` 因 `#if canImport(Metal) && FOTUFILM_VOGEL_ENABLED` 在 Windows
  编译成空实现，界面上的引擎选择器只有 Halide。
- **不含浏览器导出与 Linux Resolve 链接**（#383）：与 Windows 无关。
- **不含 OFX 引擎选择**（`fa0a63a`）：OFX 不在移植范围内。
- 未发布的 `origin/main`（#385 的 Vogel Stage 1/2 与 Digital Reference v2、#386 的
  DJI D-Log / Nikon N-Log）不在本版。
- 洋红杂点（Normal 读数时最暗处的品红噪点）本版**只记录不修**，判定见 `docs/known-issues.md`。

## 十四、1.20.0-w1 —— 统一 Print 面板、屏幕转换曲线磁贴、Shadows 与对比过渡

跟随上游 **v1.20**（`87607bf7`，2026-12-14）。上游这一版有 11 个提交、263 个文件、+35,497 / −1,871 行。
本移植取与静态图像相关的部分；相机扫描会话、Vogel 打印管线与视频不开放。

### 做的

- **统一 Print 面板（#385/#387）**：`PrintExposure.swift` 给所有会定时的输出介质统一一个「打印曝光」
  （−6…+6 EV，Auto 写它）；`PrintColour.swift` 以 CC 滤镜单位统一「打印色彩」
  （−30…+30 CC，Balance on Grey 写它）；`PrintTiming.swift`、`Pipeline.swift`、`FilmEngine.swift`、
  `NegativeScanPrint.swift` 把二者带进每种介质。旧编辑的 `screenExposure` / `screenCyan…` /
  `printerRed…` / `printLight` 仍按原键读取，非默认值时仍显示。Halide 与 CPU 回退均走同一套 `printTimed`。
- **屏幕转换曲线磁贴（#388）**：`TileSelector` 用三张曲线卡替换下拉，新增三个 `fotu.conversion.*` 图标
  （字形 215 → 218）。
- **Shadows 色盘（#391）**：`ColorGrade.lift` 把三个通道按最低者整体抬起，不再把相反通道压到 0；
  只有 Level 能把黑位压下去。
- **按住对比（#392）**：Flutter 侧 crossfade 与 original badge；Windows 的 `WindowsFrameCompositor.compare`
  把原片合成进已完成边框的孔径内，并重画 exposed 135 的片边字/条码/齿孔；`HostFrameCompositor` 新增
  `compare` 要求与默认 nil 回退。
- **负片读数性能重构（#393 共用部分）**：`ApproximateNegativeScan` 用快速选择与单遍 `measureFrame`，
  `HostNegativeScan` 缓存 512px `wholePreview`；共享代码以及默认 `reading=2` 不变。

### 随树进、不开放

- **相机扫描会话（#393）**：不接 Windows 的相机/实时正片（上游只支持 macOS 的 IOKit / ImageCaptureCore /
  Metal 路径）；`HostPlatform.current.cameras` 保持 nil，`capabilities.cameraScan=false`，工具栏 Scan
  与页面不出现。`Sources/FotufilmTether`、`NikonRawFrame`、`PixelShiftMerge`、`HostCameras`、
  `HostLiveNegative`（非 Metal 为 stub）仍随上游存在；`Package.swift` 保留 Tether 的目标与 macOS 条件依赖
  声明，但 Windows 构建不编译它，也不打包。Scan 会话的 106 条文案不汉化。
- **Vogel（#385）**：Stage 1/2 打印色调映射、Digital Reference v2、Meter Region 都不开放。
  `renderEngines` 仍只有 Halide；`canSelectMeterRegion` 严格按 `editor.isVogelEngine` 隐藏，Windows
  打印面板不会出现 Metering/Subject Area。
- **视频 Log（#386）**：DJI D-Log / D-Log 2、Nikon N-Log 的 Swift 代码随树；Windows 的 videoSource 仍为 nil，
  不显示、不验证。
- **Resolve / Final Cut（#389、#390）**：不构建、不分发；`film-engine/` 的 C++/Slang 也不在 Windows 构建中。

### 移植层与 AOT

- 10 个 overlay 文件被上游改到（`HostPlatform`、`commands`、`editor_shortcuts`、`edit_history`、
  `library_files_io`、`saved_edits`、`library_folders`、`overlays`、`toolbar`、`Package.swift`），全部
  三方合并保留 1.19 的中文与 Windows 改动。`HostPlatform.swift` 增加 `cameras`、`cameraScan`、
  `decodeScan(_:maxEdge:)` 默认实现与 `HostFrameCompositor.compare`。
- 39 个补丁：`engine_native` 与 `HostService+NegativeScan` 诊断按 1.20 重锚；`print_panel` 纯汉化补丁删除，
  译词迁入 `port/i18n/zh-ui.json`；`overlays` 补丁的 noVulkanDevice 改动并入 `overlays.dart` overlay。
- **AOT 复用 `aot-windows-119`**：`Sources/FotofilmHalide/` 与本批生成器相对 v1.19 零 diff，52 个变体未变。
  新增 `scripts/aot-fingerprint.ps1` 记录输入文件的内容 SHA-256（`aot-inputs.sha256`），`build.ps1` 在
  指纹一致时不再因重放树的新 mtime 误报；指纹不同或缺失时仍走原 mtime 拒绝。
- 汉化：词表新增 38 条（`zh-ui.json` +24、`zh-catalogue.json` +14），重放后 `zh.dart` 共 1193 条；新增/改名的
  打印控件与 3 个 Scan 色彩名称、屏幕转换标题、打印状态/提示均覆盖。

### 构建

- 上游 **v1.20**（`87607bf7`），移植版本号 `1.20.0-w1`。
- Halide 内核与 1.19 相同：52 个 Vulkan 变体 + 一套 CPU 回退核（复用 `aot-windows-119`）。
- 单文件便携版：`Fotufilm-1.20.0-w1-win64.exe`，112,044,130 B（106.9 MB），SHA-256 `38909AA0BFC268A51E8F3EEE41F9B582BC6AAC32C166B17A6AE0EAFA0B149EEB`。
  Release 只发布这一份正式版 exe；`-debug` 诊断版只在本地用于排查，不随 Release 发布。

### 与上游的差异

- 不含相机扫描会话、Pixel Shift、实时负片；不含 Vogel 引擎；不含视频 Log 输入；不含 Resolve/Final Cut 插件。
- 洋红杂点（Normal 读数时最暗处的品红噪点）本版仍未修，只做了性能重构；判定见 `docs/known-issues.md`。
- 默认平衡/默认打印设置下，1.19 与 1.20 在相同输入上的内容区成片一致（1.19 基准对比 mean 0.0、最大 2/255）。

## 十五、1.20.0-w2 —— 胶片边框片边字的 Windows 画法修复

维护修订，基于 1.20.0-w1 的上游 **v1.20**（`87607bf7`），不改上游。唯一代码改动是
`port/overlay/Sources/FotufilmHost/HostFrames+Windows.swift`（同步到 `work/1.20`）。

- **竖幅照片（rotated 布局）的片边字消失**：`drawEdgePrinting` 的 2×2 逆矩阵次对角线写反
  （`du.y` 与 `dv.x` 对调），竖幅时 `(u,v)` 全落到 [0,1] 之外、片边字覆盖率为 0。现已改成正确的逆矩阵。
  横向时 `du.y = dv.x = 0`，旧式恰好等价，所以 1.20.0-w1 的验证没有暴露。
- **120 / 16mm / Super 35（`horizontalTransport == false`）的片边字与 DX 条码**：`drawEdgePrinting`
  与 `drawEdgeBars` 漏了 Mac `PrintFrameRenderer` / web `print-frame-renderer.js` 的
  `translate(widthMM,0); rotate(π/2)` 换算（`(x,y) → (widthMM−y, x)`）。旧版 120 的 KODAK 200
  画到顶边、16mm 的 FN73 落到画布外；现在沿输片方向印在片边。`draw` 与 `compare` 共享此换算。
- **`photoRect()` 的 rotated 分支**：x 用错（对称孔径时碰巧正确），影响旋转布局下的相纸/纸夹遮光与
  涂饰；按 Mac/web 的公式改为 `(x: py/scale, y: px/scale)`。与胶片边框无关。

验证（release exe，fresh 用户目录，driver）：竖幅 3264×4514 JPEG + Gold 200 + 35mm 出现竖排
片边字 `KODAK GB 200-7` 与 `1`/`1A`；竖幅 + Portra 400 的片边字与右侧 DX 条码同时正常；
120 + Gold 200 的 `KODAK 200` 回到左侧竖排；16mm + Eterna 500 的 `FN73` 回到片边。横向 35mm 基线
除标题栏日期 71 个像素外与 1.20.0-w1 逐像素相同；compare 前后逐像素相同。竖幅 0.5 倍 JPEG 导出
（2195×2383）带片边字；单文件 exe `--extract-only` 得 378 文件 + `complete.flag`，`--runtime-dir`
 的竖幅截图与 dist/app 的 w2 截图同哈希。

构建：复用 `aot-windows-119`（AOT 未重生成）；`Fotufilm-1.20.0-w2-win64.exe`，112,045,948 B，
SHA-256 `40A8976928E7C91F34036C1CBEB722701455358E8A1648585B2D2850C42BA57D`。正式版只发布这一份 exe；debug 不随 Release 发布。
与上游的差异同 1.20.0-w1；没有新增功能边界，也没有其它上游改动。

## 十六、1.20.0-w3 —— 路径、印相边框、启动器与引擎健壮性修复

维护修订，基于 1.20.0-w2 的上游 **v1.20**（`87607bf7`），不改上游。修正一批 Windows 移植层缺陷：

- **Windows 路径分隔符**：`photo_strip.dart` 的 `StripItem.name` / `folderOf` / `open()` 与 `editor.dart`
  的 `openPaths` 只按 `/` 切分，`C:\...` 路径下邻居不加载、名称显示整条路径；`photo_library.dart` 的
  `keyOf` / `addFolder` / `renameAt` / `trashFiles` 对盘符根（`D:\`、`D:/`）产生双斜杠匹配失败。
  新增统一的 `pathFolder` / `pathFolderKey` / `pathInside` / `pathJoin` / `samePath` / `libraryFolderPath`
  helper（`library_model.dart`），库扫描对消失/不可读条目与坏链接逐项跳过，重命名校验补齐 Windows 非法字符、
  尾点/尾空格、255 长度与保留名（`CON`、`NUL`、`COM1-9` 等），并新增 `windows_paths_test.dart`。
- **印相边框合成器**（`HostFrames+Windows.swift`）：`photoRect()` 改为 Mac 公式（不再假设孔径居中）；
  4×5 片夹缺口由矩形改为经 placement 映射的椭圆；lustre 椭圆按 placement 映射，旋转纸张/载片落点正确；
  统一 `developedOrigin`，修正 exposed / Emulsion Border / 无 strip 路径的片边偏移；`Lettering.mask` 修复
  GDI 选入对象未恢复导致的泄漏并缓存字形遮罩（上一轮 1.20.0-w3 开发中完成，一并计入）。
- **16-bit 带框导出**：`HostCodecs+Portable.swift` 在 16-bit 合成器返回 nil（超过 90M 像素上限）时直接抛
  `HostEngine.Failure`，不再静默 `>>8` 写成 8-bit 文件。
- **扫描负片与 RAW Corrections**：`HostService.swift` 在 `negativeReading != nil` 时不再把 `UnexposedEdge`
  当胶片条带发给排版器，改用合成器已支持的“无 strip → 绘制片基/片边”回退；`HostCodecs+Portable.swift` 的
  `working()` 补 `decodeUncorrected`，关闭 RAW 校正时走无镜头校正、整传感器区域的解码。
- **启动器与打包器**（`packaging/launcher.cpp`）：`--clean` 只清理 launcher 受管基目录下的 16 位哈希运行时
  目录，自定义 `--runtime-dir` 不删任何兄弟目录；`RemoveTree` 不跟随 reparse point；重写首次解包安装竞态
  （等待锁期间检查 `complete.flag`、绝不删除已完成运行时、`complete.flag` 写入失败即报错）；打包器
  `ValidRelativePath` 按路径段校验（放行 `a..b.png`）、`Collect` 修复 `--input` 尾分隔符截断首字符并跳过
  junction/symlink。
- **窗口与 DPI**（`win32_window.cpp` / `flutter_window.cpp`）：初始窗口按 DPI 缩放后适配显示器工作区，
  `WM_DPICHANGED` 建议矩形同样限幅；实现驱动的 `setContentSize`。
- **Halide / CPU / C ABI**：`fotufilm_engine_destroy` 不再释放进程级 Halide 设备（设备进程内只建一次，
  退出或显式 `fotufilm_halide_shutdown` 时幂等释放，`set_film_tiles` 与释放共用锁并检查 `released`）；
  CPU 回退入口补 64 位溢出安全的 tile 边界校验；`CInterface.swift` 的 acquire 失败路径归还 surface、
  目标容量计算改用 `*ReportingOverflow` 防止 Swift 溢出 trap。
- **其余**：`MappedBuffer` Windows 写入加锁并按 4 GiB 分块；缩略图仅成功才标记 `fresh`、失败/取消可重试且
  旧代际不误删新状态；诊断构建修复环境变量越界读取、完整建目录链、`FILE_APPEND_DATA` 追加、`.log.1` 清理、
  `FOTUFILM_DIAG=0` 与 `RecordCrash` 去 stdio。

验证：`build.ps1 -SkipEditor -SkipPackage` 编译并链接 `FotufilmHost.dll` 成功；4 个 runner C++ 文件按项目
`/W4 /WX` 编译通过（`diag.cpp` 两种诊断开关均通过）；`launcher.cpp` 两种变体编译通过并做了临时打包行为测试；
改动相关 Dart 文件 `dart analyze` 无问题，路径/库模型/缩略图重试等测试通过；干净上游 + overlay + 全部 43 个
补丁可重建当前 `work/1.20` 文件；`git diff --check` 干净。

1.20.0-w3 release exe 冒烟（fresh 用户目录，driver）：`--extract-only` 得 378 个文件含 `complete.flag`，解包出的
`fotufilm.exe` / `libfotufilm.dll` 与 `dist/app` 哈希一致；打开 9.9 MB 竖幅 JPEG（4389×4765）选 Gold 200 与
35mm Film Border，片边字 `KODAK GB 200-7`、`1A`、`1` 正常；`windowSize:[1280,800]` 成功且截图 1280×800；
导出 JPEG 4389×4765（7,773,091 B）与 16-bit RGB LZW TIFF 4389×4765（130,959,694 B）成功。未做真实
Vulkan 设备、多显示器与全部修复项的逐项 GUI 回归。

构建：上游 **v1.20**（`87607bf7`），移植版本号 `1.20.0-w3`；复用 `aot-windows-119`（52 个 Vulkan 变体 +
CPU 回退核；`FotufilmHalide.h` 仅注释改动，内核输入未变）。单文件便携版 `Fotufilm-1.20.0-w3-win64.exe`，
112,064,401 B，SHA-256 `9202B776510604774F5D81345F1E93E0F713E0040D51C9BD7FFB9090451F0427`。
正式版只发布这一份 exe；`-debug` 诊断版只在本地用于排查，不随 Release 发布。
