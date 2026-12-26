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

2026-12-26：开发环境和工程骨架已就绪，正在做里程碑 1（显影）。固件已烧录到 Sticky，串口耗时正常：显影每步 0.53 s。**画面观感和按键还待肉眼确认**，见 [真机测试记录](docs/真机测试记录.md)。

### 里程碑 1 固件

开机自动播放一次：清成白片 → 从下往上显影 → 等 1 秒 → 定影成 4 级灰。竖拍用一张真实的黑白照片，横拍用程序生成的测试图。

换测试照片（自动转正、缩小、转灰度），然后重新编译：

```bash
swift tools/photo_to_pgm.swift 照片.jpg devices/reterminal-sticky/targets/examples/epd_hello/main/photos/test_portrait.pgm
```

| 按键 | 作用 |
| --- | --- |
| 顶键 | 重播 |
| 上键 | 换下一组显影参数并播放 |
| 下键 | 在竖拍和横拍测试图之间切换并播放 |

白边左侧的小方块个数表示当前参数组：1 柔和、2 默认、3 推进感强、4 粗颗粒、5 屏幕较慢。串口会输出每一步的耗时。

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

工程由 CodeCraft 的 `esp-idf/reterminal-sticky` 目标导出，目前的应用代码仍是官方 `epd_hello` 示例。开发规则见 [AGENTS.md](AGENTS.md)。

## 电脑测试

```bash
tests/snapshake_core/run.sh
```

```bash
tests/bsp_epd/run.sh
```

前者检查显影算法和排版，后者用模拟屏幕检查驱动的命令顺序。两者都不能代替真机测试。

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
