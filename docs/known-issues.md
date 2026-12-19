# 已知问题

## 洋红杂点（负片扫描，Normal / 无胶片时最明显）

**现象**：扫描负片按「正常」（不加胶片）出图时，画面最暗处出现成片的洋红/品红色噪点，
把曝光提亮也无法消除；换成真实胶片（如 Kodak Portra 400）后明显减轻。

**复现**：
1. 打开一张负片扫描（相机 RAW 或扫描件），胶片选「正常」（无胶片）。
2. 预览记为 full，导出 2048px JPEG。
3. 最暗处（透明片基、阴影）可见品红噪点。

**这一版只记录判定，不改代码。** 依据：决定负片最暗端的两条路径本版没有变化——

- 最密端的求解仍是 `Sources/FotufilmCore/ApproximateNegativeScan.swift:453`（`denseEnd`）与
  `:468`（`channelEnds`）：读数取「片基减去眩光」后的三通道最大密度，三通道各自独立，
  因此片基采样若三通道不相等，最密端就会被拉出彩色偏移。
- 片夹的剔除规则仍是 `Sources/FotufilmHost/HostNegativeScan.swift:140`：
  `negative.readsModel ? try self.holder(...) : nil`。旧读数（`reading = 1`）不做片夹检测，
  于是片夹的亮边被算进画面，最暗端读数被抬高，反相后成为品红噪点。

上游 1.19 只在这条链上**加了两处缓解**，没有改根因：
背光锚定（`ApproximateNegativeScan.swift` 的 backlight 分支）与密度域彩色去噪
（`NegativeScanDenoise`，新扫描默认 0.5）。

**缓解办法**（本版可用）：
- 胶片选一张真实胶片，而不是「正常」。
- 片基取样时改用**背光**（点空白灯箱），让三通道锚点相等。
- 在负片面板把「彩色噪点」提到 0.8 以上。

**下一步（1.20 仍没做）**：在读数里让最密端按片基的三通道比例归一，或对旧读数也做片夹检测。

1.20.0-w1 只把这几个读数函数换成快速选择并合进一次遍历，没有改变最密端的算法，也没有对旧读数启用片夹检测；根因仍在。

## 判定用的日志行

诊断版（`-debug`）在日志里写出读数决策：

```
fotufilm diag reading: film=... scan=WxH border=[...] clear=[...] flare=[...] dense=[...] midtone=[...] model=... light=... reading=2 holder=... frameLight=... crop=...
```

`border` 与 `clear` 三通道相差越大、`dense` 越接近 `clear`，洋红越明显。
