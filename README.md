# SnapShake（摇显）

用 reTerminal Sticky 做理光 GR 的「拍立得」：拍到满意的照片后摇一摇 Sticky，照片自动传到墨水屏，从下往上显影。

## 文件

| 文件 | 内容 |
| --- | --- |
| [方案.md](方案.md) | 硬件配置、实现方案、显影算法、交互、落地步骤 |
| [prototype.html](prototype.html) | 交互原型，用浏览器直接打开。可调显影的步数、过渡带和颗粒 |

## 当前状态

2026-12-26：方案和原型已完成，正在原型里调显影参数。**还没有固件，也没有在 Sticky 真机上测试过。**

接下来：

1. 用自己的 GR 黑白照调好显影参数，写进方案，设为原型默认值。
2. 写显影测试固件，测连续局刷的单步耗时和灰阶画质。烧录会覆盖 Sticky 现有固件，烧录前要先确认。
3. 按方案第 5 节的阶段继续。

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
