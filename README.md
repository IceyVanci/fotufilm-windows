# Fotufilm for Windows (unofficial)

Fotufilm（[fotufilm.com](https://fotufilm.com)）的非官方 Windows 移植，附带简体中文界面。

> **Not affiliated with, endorsed by, or sponsored by MUAStudio Inc.**
> 与 MUAStudio Inc. 无隶属、授权或赞助关系。

上游项目：[DhaliwalX/fotufilm-engine](https://github.com/DhaliwalX/fotufilm-engine)

> **通知：原始项目已推出 Windows 版本的应用。** 在官方版本结束 beta 之后，本项目将停止更新，请使用官方版本。
>
> 官方 Windows 版下载：[Fotufilm-Windows-x86_64.zip](https://github.com/DhaliwalX/fotufilm-engine/releases/download/v2.0-beta.7/Fotufilm-Windows-x86_64.zip) · [官方 Releases（获取最新版本）](https://github.com/DhaliwalX/fotufilm-engine/releases)

## 状态

跟随上游 **1.20**，移植版本号 `1.20.0-w3`（2027-01-01：修 Windows 路径分隔符、印相边框、启动器首次安装竞态、Halide 设备生命周期、导出与诊断日志等问题）。

## 这个移植做了什么

| 类别 | 内容 |
|---|---|
| 构建 | Swift 6.2 Windows 工具链 + MSVC，Halide 走 AOT 核（Vulkan，另加一套 CPU 回退核；无 JIT） |
| 平台层 | Win32 内存映射替换 POSIX mmap、Windows 宿主能力（浏览器/资源管理器/回收站） |
| 界面 | Flutter Windows runner，简体中文界面 |
| 发行 | 单文件便携版 |

详细清单见 [NOTICE-PORT.md](NOTICE-PORT.md)（Apache-2.0 第 4(b) 条要求的变更声明）。

## 功能范围

**只支持静态图片。** 这个移植没有接入视频与影片的宿主层：影片的导入、播放和导出在界面上不会出现，不是隐藏，是引擎自己关闭了这条路径。

| 能力 | 本版本 |
|---|---|
| 静态图片：RAW、JPEG、PNG、TIFF、HEIF、OpenEXR | ✅ |
| 尼康高效率 NEF（HE / HE*）：Z 6III、Z 8、Z 9、Z f | ✅ 解码器回移进 libraw，见 NOTICE-PORT 第九节 |
| 负片扫描：新读数（密度去噪、片基三选、平衡模式、两点交叉、通用负片）、卷测光 | ✅ 读数 1.19 的 `reading = 2`；旧读数编辑仍按旧路径出图 |
| 印相边框（胶片、反相胶片、幻灯片、纸张、载体、感光乳剂、装裱） | ✅ 几何、材料、边缘文字、DX 条码、纸面光泽、片基黑点同 Mac 版 |
| 统一 Print 面板：打印曝光 ±6 EV（带自动）、打印色彩 ±30 CC（带按灰平衡） | ✅ 旧编辑的屏幕曝光 / CMY / 印片光号仍可读；只动打印阶段，不改相机与胶片曝光 |
| 屏幕转换曲线磁贴：参考曝光 / 分级印相 / 自动色阶 | ✅ 三张曲线卡，替代旧下拉 |
| Shadows 色盘修正、按住对比平滑过渡 | ✅ 暗部不再压掉反色通道；带边框的对比在 Windows 用原片合成 |
| 批量导出、缩略图 | ✅ |
| 视频 / 影片 | ❌ 引擎的影片层由各平台的媒体框架提供，Windows 侧未接入 |
| 插件安装、检查更新、社区胶片包 | ❌ 对应的宿主服务尚未接入 |
| Lightroom Classic 往返 | ❌ 不含（上游从 1.18 起提供，宿主在 macOS） |
| 手机 / 平板布局 | ❌ 桌面窗口专属 |

## 系统要求

- Windows 10 1903+ / Windows 11，x64
- 支持 AVX2 的 CPU（启动时检测，不支持会显示说明并退出）
- 支持 Vulkan 的显卡。没有时自动改用 CPU 出图（同样需要 AVX2），主界面顶部会常驻提示，预览与导出明显变慢

## 更新提示

启动约三秒后，程序会向 GitHub 请求一次 `fotufilm-windows` 仓库的发布列表（每天最多一次）。
有新版本时，工具栏下会出现一条提示，可以「查看」打开发布页，或「忽略」这一版。
没有更新、断网、请求失败，都不会显示任何内容。这一次请求会向 GitHub 暴露你的 IP 与当前版本号。
不想让它联网：设置环境变量 `FOTUFILM_NO_UPDATE_CHECK=1`。

## 仓库结构

| 路径 | 内容 |
|---|---|
| `port/overlay/` | 移植自己写或改定的文件，按仓库内相对路径摆放 |
| `port/patches/` | 相对上游 tag 的 unified diff |
| `port/i18n/` | 汉化词表与重写器 |
| `port/vcpkg-overlay/` | 带补丁的 vcpkg 端口（libraw 的尼康 HE/HE* 解码器） |
| `scripts/sync-upstream.ps1` | 把移植层重放新的上游版本上 |
| `scripts/build.ps1` | 引擎 + 界面 + 单文件打包 |
| `packaging/` | 启动器与压缩打包器的源码 |
| `upstream.lock` | 当前携带的上游 tag 与 commit |
| `docs/` | 构建说明、跟随上游的流程 |

这里不放上游代码。重放方式见 [port/README.md](port/README.md) 与 [docs/upstream-sync.md](docs/upstream-sync.md)。

## 许可

- 本项目新增的代码：**Apache-2.0**
- 上游代码：**Apache-2.0**（MUAStudio Inc.）
- 47 个胶片配置与编辑器字形：**CC BY-SA 4.0**，版权归 MUAStudio Inc.，原样分发

仓库根目录带有 `LICENSE`、`NOTICE`、`LICENSING.md`、`THIRD_PARTY_NOTICES.md` 与 `licenses/`；
发行包内同样附带这些文件。对上游的改动见 `NOTICE-PORT.md`。

## English

An unofficial Windows port of [Fotufilm](https://fotufilm.com) with a Simplified Chinese interface.
Not affiliated with MUAStudio Inc. Code under Apache-2.0; the 47 film profiles and editor glyphs
remain CC BY-SA 4.0, (c) MUAStudio Inc., redistributed unmodified.

The upstream project now ships an official Windows app; once it leaves beta, this port will stop
receiving updates. Please use the official app: [Fotufilm for Windows](https://github.com/DhaliwalX/fotufilm-engine/releases/download/v2.0-beta.7/Fotufilm-Windows-x86_64.zip)
([releases](https://github.com/DhaliwalX/fotufilm-engine/releases)).

**Still images only.** The engine's movie layer is not wired on Windows, so video import, playback
and movie export are absent. Plug-in installation, update checks and community film packs are also
off: those host services are not implemented for this platform.

The repository carries no upstream code: `port/` holds the port layer and `scripts/sync-upstream.ps1`
replays it onto an upstream tag.
