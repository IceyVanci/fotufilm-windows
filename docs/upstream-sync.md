# 跟随上游

这个移植不 fork 上游，也不向上游提 PR。跟随的方式是**在新版本上重放移植层**。

```
scripts\sync-upstream.ps1 -Tag v1.15
  ├ vendor/upstream        克隆并检出该 tag（只读）
  ├ work/1.15              干净副本
  ├ 铺 port/overlay        移植自己写的文件
  ├ git apply port/patches 对上游文件的改动
  ├ node port/i18n/apply-zh.cjs --root work/1.15 --apply
  ├ node port/i18n/check-zh.cjs --root work/1.15
  └ 更新 upstream.lock
scripts\build.ps1 -Source work\1.15 -Version 1.15
```

## 一次同步要多久

按 1.15、1.16 与 1.17 三次的实测：

- **1.15**：上游 6 个提交、32 改 56 增，移植层第一次落地。
- **1.16**：上游 7 个提交、65 个文件、+4962 / −2053。9 个新文件全是手机画廊，与 Windows 无关；**`Sources/FotofilmHalide/`、控件目录、`Package.swift`、AOT 生成器全部零改动**，所以 AOT 核与桥接槽位都不用重生成。12 个冲突文件里 11 个的差异只是中文换英文，按规矩② 移出 overlay 即可，真正要人脑合并的只有 `host_window.dart`。
- **1.19**：上游 13 个提交、230 个文件、+59955 / −710。三项连锁：① `Stages/Exposure.h` 与 `Sampling.h` 的曝光 LUT 改成 3 个画面分区 × 11 档亮度，**全部 AOT 核作废**；② 两个补丁（`expose_panel`、`negative_panel`）本来就是纯汉化，删掉补丁、把词条交给重写器就行；③ 上游重写了负片读数（`NegativeScanDenoise`、`ReflectancePriorTable`、`PlainNegativeScanModel` 等 2700 行），新增 137 条界面文案。Vogel 引擎只有 Metal 与 WebGPU 后端，`Package.swift` 只对 macOS 声明目标，移植保持 v1.18 的清单即可。
- **1.20**：上游 11 个提交、263 个文件、+35,497 / −1,871。体积的大头是 **#393 相机扫描会话**（88 个文件、21,159 行，macOS only）与 **#385 Vogel Stage 1/2**；Windows 取通用打印流程（#387）、屏幕转换曲线磁贴（#388）、Shadows 色盘修正（#391）、按住对比过渡（#392）与负片读数性能重构。overlay 10 个与 patch 目标 13 个被改到，3 个补丁重锚；`print_panel` 补丁与 `overlays.dart` 补丁退役（前者交词表，后者并入 overlay）。`Sources/FotofilmHalide` 与生成器零改动，复用 `aot-windows-119`；`build.ps1` 新增 `scripts/aot-fingerprint.ps1` 的内容指纹，解决重放过后的 mtime 误报。新增 3 个字符图标，字形 215 → 218。
- **1.17**：上游 11 个提交、271 个文件、+35555 / −17895，是 1.16 的六倍多。三项连锁成本：① 引擎配置布局新增 19 个槽（含 `SCAN_BALANCE` 3×65），**全部 AOT 核作废**；② `aot-variants.json` 的变体表 46 → 52；③ 上游升到 Flutter 3.50 / Dart 3.14，`ListView.cacheExtent` 换成 `scrollCacheExtent`、Material 拆成 `package:material_ui`，**不升 SDK 就得把这些 API 改回去**。好消息是新增的 13 个 `Sources/` 文件全部不含 Apple-only 依赖，`Package.swift` 依然零改动。18 个 overlay 与 13 个补丁目标被上游改到，全部靠三方合并吸收。

每次都要额外付的：重放只产出**源码树**，不产出构建前置物。构建前必须先 `flutter pub get`，再跑 `flutter/tool/prepare.ps1`（生成 215 个字形与 `controls.json`）。`pub get` 会为插件建符号链接，本机开发者模式对 `CreateSymbolicLink` 不生效（错误 1314），提权也不必：先用 `cmd /c mklink /J` 在 `windows/flutter/ephemeral/.plugin_symlinks` 与 `linux/flutter/ephemeral/.plugin_symlinks` 下按 `.flutter-plugins-dependencies` 建好目录联接，`flutter build` 检查的是「链接存在且目标一致」，目录联接同样通过，于是不再尝试建符号链接。1.17 起 SDK 与 pub 都走中国镜像（`FLUTTER_STORAGE_BASE_URL` / `PUB_HOSTED_URL`），`pub get` 不必再 `--offline`。

AOT 生成不要在 harness 的前台/后台任务里跑：任务会随会话重启被杀。用 `tools\aot-117-resume.ps1`，它以 `.lib` 是否存在决定跳过，杀掉也能续跑。


| 上游变更 | 需要做的 | 实测 |
|---|---|---|
| 文档、网页 | 重放一遍即可 | 10 分钟 |
| 界面文案 | 重放，扫描器列出没有的词条再补 | 30 分钟 |
| 新增控件 / 目录 | 补词条，可能补图标 | 1–2 小时 |
| 改 Halide 阶段（`Sources/FotufilmHalide/Stages/*.h`） | 重新生成全部 AOT 核：`tools/generate-halide-aot-windows.ps1`（Vulkan 52 变体 + 共用运行时）与 `tools/generate-halide-cpu-windows.ps1`（CPU 回退 7 个核），两者写进同一个 `-AotDir` | 机器时间 30–60 分钟（52 变体、10 路并行），CPU 那套另加 2–4 分钟 |
| 改引擎 C ABI | 改 Host 与 FFI | 半天起 |

## 最容易出事的三处

**① 键被翻译。** `c.sliders()` 的分组名、`grade$band$axis` 的色带与轴名、`palette.systemColors`
的颜色令牌都是引擎读回去的标识。1.14.0-w1 里 `grade_deck.dart` 的色带名被翻成中文，
参数键变成 `grade阴影暖度`，调色盘写入全部落空且不报错。现在 `port/i18n/check-zh.cjs`
在每次构建前断言这一点。

**② AOT 核没跟着重生成。** Halide 阶段的头文件变了、或 `config-layout.json` 动过，全部变体作废（1.17 是 52 个）；不重生成的话
Swift 用新常量、核里跑旧曲线，预览与导出不一致。`scripts/build.ps1` 会比较阶段头与
AOT 核的时间戳，旧了直接报错退出。

**③ 补丁漂移。** 上游改了我们也在改的文件时，`git apply` 会拒绝。这是必须付的成本，
但范围被压在 `port/patches` 里，看得见、改得动。处理办法见 [port/README.md](../port/README.md)。

## 版本号

上游的 `version.env` **不随发布更新**——v1.15 里它仍写着 `MARKETING_VERSION=1.14`。
所以版本一律从 tag 取，`upstream.lock` 记录当前携带的 tag 与 commit。
移植版本写作 `1.15.0-w1`：上游发布号 + `.0-w` + 移植修订号。
