# SnapShake（摇显）

用 reTerminal Sticky 做理光 GR 的「拍立得」：拍到满意的照片后摇一摇 Sticky，照片自动传到墨水屏，从下往上显影。

## 文件

| 文件 | 内容 |
| --- | --- |
| [docs/需求计划.md](docs/需求计划.md) | 需求范围、架构、里程碑和验收标准，执行时以它为准 |
| [docs/真机测试记录.md](docs/真机测试记录.md) | 真机实测数据、观感和已修复的问题 |
| [方案.md](方案.md) | 硬件配置、实现方案、显影算法、交互 |
| [prototype.html](prototype.html) | 交互原型，用浏览器直接打开。可调显影的步数、过渡带和颗粒 |

## 当前状态

2026-12-26：开发环境和工程骨架已就绪，里程碑 1（显影）已完成并在真机上确认，里程碑 2（摇晃与休眠）基本操作已在真机上通过，唤醒率、走路误触发和深睡耗电没有测。里程碑 3（取片）基本操作已在真机上通过：配对、回连、取片、方向，以及没有新照片、相机关机和中途断开的处理。次数没有达到计划里的 20 次。里程碑 4（文字提示、提速、低电量）主要情况已在真机上通过。发布 `v0.1.0` 前还缺的验证见测试记录末尾。实测数据见 [真机测试记录](docs/真机测试记录.md)。

| 操作 | 作用 |
| --- | --- |
| 摇一摇，或短按顶键 | 从相机取最新一张 JPEG 并显影。还没配对时，短按顶键开始配对 |
| 长按顶键 2 s | 锁定或解锁摇晃。声音由高到低是锁定，由低到高是解锁 |
| 同时按住上、下键 3 s | 重新配对相机 |

| 声音 | 含义 |
| --- | --- |
| 短音一声 | 开始取片，或打印完成 |
| 短音两声 | 开始配对。相机要开机并打开蓝牙，在相机屏幕上确认 |
| 由低到高 | 配对成功 |
| 长音一声 | 没有新照片，屏幕不变 |
| 长音三声 | 失败，旧照片保留 |

取片、配对和失败时，照片下方的白边会显示文字，休眠前自动清掉。电量过低时响长音两声，显示「请充电」，不开无线。

30 s 没有操作就进入深睡，摇晃或按顶键唤醒。串口会输出唤醒原因、摇晃强度、每步耗时和电量。

## 构建

需要 ESP-IDF 6.0.2 和 [CodeCraft CLI](https://github.com/Seeed-Solution/codecraft-ai-hardware) 0.5.1。构建不会烧录设备。

```bash
source tools/idf-env.sh
```

```bash
codecraft lock-project . --toolchain
```

```bash
codecraft build-project .
```

工程由 CodeCraft 的 `esp-idf/reterminal-sticky` 目标导出，应用代码在该目标的 `epd_hello` 目录。开发规则见 [AGENTS.md](AGENTS.md)。

## 电脑测试

```bash
tests/snapshake_core/run.sh
```

```bash
tests/snap_motion/run.sh
```

```bash
tests/camera_link/run.sh
```

```bash
tests/bsp_epd/run.sh
```

依次检查显影算法和照片转正、摇晃识别、查找和等待新照片的规则、屏幕驱动的命令顺序。都不能代替真机测试。

## 修改提示文字

文字是预先画好的点阵。改 `tools/caption_bitmaps.py` 里的文字后重新生成，需要 Pillow 和思源黑体（Noto Sans SC Medium）：

```bash
python3 tools/caption_bitmaps.py NotoSansSC-Medium.otf devices/reterminal-sticky/targets/examples/epd_hello/components/snapshake_core/src/snap_caption_data.c
```

## 分支

| 分支 | 用途 |
| --- | --- |
| `main` | 已发布版本 |
| `develop` | 集成分支 |
| `feat/*`、`fix/*`、`chore/*`、`docs/*` | 从 `develop` 切出，构建和测试通过后合并回去 |

## 参考工程

以下工程只读引用，不在其中改动：

- `~/Documents/SnapBadge-JS`：理光相机的蓝牙、热点和取图协议
- `~/Documents/BabyWeek`：Sticky 的屏幕、IMU、蜂鸣器和深睡驱动
- `~/.gemini/antigravity/scratch/sticky-dino-game`：Sticky 屏幕的连续快刷
