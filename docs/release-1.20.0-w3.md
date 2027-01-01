# Fotufilm for Windows 1.20.0-w3

1.20.0-w3 是 1.20.0-w2 的维护修订，修 Windows 移植层的一批缺陷。上游仍是 **v1.20**
（2026-12-14，`87607bf7`）；功能范围、系统要求与 1.20.0-w1/w2 相同。

## 修了什么

### 路径与库
- **Windows 路径分隔符**：`photo_strip.dart`（`StripItem.name`、`folderOf`、`open()` 的目录列表与邻居文件名）与
  `editor.dart` 的 `openPaths` 原来只按 `/` 切分，`C:\...` 路径下同文件夹邻居不加载、名称显示整条路径；
  `photo_library.dart` 的 `keyOf` / `addFolder` / `renameAt` / `trashFiles` 对盘符根（`D:\`、`D:/`）匹配失败。
  现统一使用 `library_model.dart` 的分隔符感知 helper，`C:\Photos` 与 `C:/Photos` 视为同一目录，盘符根正常。
- **库扫描与改名**：`library_files_io.dart` 扫描时逐项跳过消失/不可读的文件与坏链接（一次失败不再丢掉整个文件夹）；
  重命名拒绝 Windows 非法字符、控制字符、尾点/尾空格、超长名称与保留名（`CON`、`NUL`、`COM1-9` 等）。
  新增 `windows_paths_test.dart` 覆盖这些情况。

### 印相边框与导出
- **合成器**（`HostFrames+Windows.swift`）：`photoRect()` 改为 Mac 公式；4×5 片夹缺口改为经 placement 映射的
  半椭圆；lustre 椭圆按 placement 映射（旋转纸张/载片落点正确）；统一 `developedOrigin`，修正 exposed /
  Emulsion Border / 无 strip 路径的粘贴偏移；`Lettering.mask` 恢复选入的 GDI 对象（不再泄漏）并缓存字形遮罩。
- **16-bit 带框导出**：超过 16-bit 合成器 90M 像素上限时抛出明确错误（提示换更小尺寸），不再静默 `>>8` 写出
  8-bit 文件。未带框的 16-bit 导出与所有 8-bit 路径不变。
- **RAW Corrections**：Windows 工作副本解码路径补 `decodeUncorrected`，关闭校正时走无镜头校正、整传感器区域。
- **扫描负片**：`negativeReading != nil` 时不再把 `UnexposedEdge` 当胶片条带交给排版器，改用合成器的无 strip
  （绘制片基/片边）回退，预览、导出、compare 一致。

### 启动器、窗口与引擎
- **启动器 / 打包器**（`packaging/launcher.cpp`）：`--clean` 只清理受管基目录下的 16 位哈希运行时目录，自定义
  `--runtime-dir` 一律不动；`RemoveTree` 不跟随 reparse point；重写首次解包竞态（等待锁时检查 `complete.flag`、
  不删除已完成的运行时、`complete.flag` 写入失败即报错）；打包器相对路径按段校验（放行 `a..b.png`），
  `--input` 带尾分隔符不再截掉顶层名称首字符，跳过 junction/symlink。
- **窗口与 DPI**（`win32_window.cpp` / `flutter_window.cpp`）：初始窗口按 DPI 缩放后适配显示器工作区，
  `WM_DPICHANGED` 同样限幅；实现驱动的 `setContentSize`（`windowSize` 命令在 Windows 可用）。
- **Halide / CPU / C ABI**：`fotufilm_engine_destroy` 不再释放进程级 Halide 设备（进程内只建一次，退出或显式
  `fotufilm_halide_shutdown` 幂等释放；`set_film_tiles` 与释放共用锁并检查 `released`）；CPU 回退入口补 64 位
  溢出安全的 tile 边界校验；`CInterface.swift` 的 acquire 失败路径归还 surface，目标容量计算防 Swift 溢出 trap。
- **其它**：`MappedBuffer` Windows 写入加锁并按 4 GiB 分块；缩略图仅成功才标 `fresh`、失败/取消可重试且旧代际
  不误删新状态；诊断构建修复环境变量越界读取、完整创建目录链、`FILE_APPEND_DATA` 追加、`.log.1` 清理、
  `FOTUFILM_DIAG=0` 与 `RecordCrash` 去 stdio。

## 验证（1.20.0-w3 release exe，fresh 用户目录，driver）

- 单文件 exe `--extract-only`：378 个文件（含 `complete.flag`）；解包出的 `fotufilm.exe`、`libfotufilm.dll` 与
  `dist/app` 中构建产物哈希一致。
- 打开 9.9 MB 竖幅 JPEG（4389×4765 画面），选 Gold 200、Film Border（35mm）：片边字 `KODAK GB 200-7`、`1A`、`1`
  正常出现；界面显示 `Fotufilm 1.20 · 2027-01-01`。
- 驱动 `windowSize: [1280, 800]` 成功，截图 `01-portrait.png` / `02-after-export.png` 均为 1280×800。
- 导出 JPEG：4389×4765，7,773,091 B；导出 TIFF：4389×4765，16-bit RGB（LZW），130,959,694 B。
- 构建期验证：`build.ps1 -SkipEditor -SkipPackage` 编译链接 `FotufilmHost.dll` 通过；4 个 runner C++ 文件按
  项目 `/W4 /WX` 编译通过（`diag.cpp` 两种诊断开关均通过）；`launcher.cpp` 两种变体编译通过并做临时打包行为
  测试；改动相关 Dart 文件 `dart analyze` 无问题，路径/库模型/缩略图重试等测试通过；干净上游 + overlay + 全部
  43 个补丁可重建当前 `work/1.20` 文件。
- 未做：真实 Vulkan 设备/多显示器/全部修复项的逐项 GUI 回归（仅编译、单元级与上述冒烟）。

## 构建

- 上游 **v1.20**（`87607bf7`），移植版本号 `1.20.0-w3`。
- AOT 复用 `aot-windows-119`（52 个 Vulkan 变体 + CPU 回退核）。本次 `Sources/FotofilmHalide/include/FotufilmHalide.h`
  只改了注释（`fotufilm_halide_shutdown` 语义说明），未改内核输入，AOT 无需重生成。
- 单文件便携版：`Fotufilm-1.20.0-w3-win64.exe`，112,064,401 B，SHA-256
  `9202B776510604774F5D81345F1E93E0F713E0040D51C9BD7FFB9090451F0427`。
  本 Release 只发布这一份正式版 exe；`-debug` 诊断版只在本地用于排查，不随 Release 发布。

## 已知问题

- 洋红杂点（负片扫描 Normal 读数）根因未修，见 `docs/known-issues.md`。
- 16-bit 带框导出超过 90M 像素会在导出时报错；导出对话框的尺寸预检尚未按位深/边框预估（不会静默降位）。
- 上游 main 截至 2027-01-01 已到 v2.0-beta.7；本版仍基于 v1.20，未同步上游。

## 系统要求

- Windows 10 1903+ / Windows 11，x64。
- 支持 AVX2 的 CPU；没有支持 Vulkan 的显卡时自动用 CPU 回退核出图。
- 只支持静态图像，不支持视频。

---

*这是 Fotufilm 的非官方 Windows 移植，与 MUAStudio Inc. 无隶属、授权或赞助关系。*
