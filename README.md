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

TF 相册只保存预览，原片请在相机上另行备份。首次启动且屏上没有照片时，按插画下方三步操作。配对成功不会自动取旧片。换机请先按住下键，再按住灰色顶键 3 秒，听到提示音或看到换机确认后松开两键，再按上键确认或下键取消。详见[操作和验收步骤](docs/P0交互.md)。

2026-12-26：开发环境和工程骨架已就绪，里程碑 1（显影）已完成并在真机上确认，里程碑 2（摇晃与休眠）基本操作已在真机上通过，唤醒率、走路误触发和深睡耗电没有测。里程碑 3（取片）基本操作已在真机上通过：配对、回连、取片、方向，以及没有新照片、相机关机和中途断开的处理。次数没有达到计划里的 20 次。里程碑 4（文字提示、提速、低电量）主要情况已在真机上通过。发布 `v0.1.0` 前还缺的验证见测试记录末尾。实测数据见 [真机测试记录](docs/真机测试记录.md)。

| 操作 | 作用 |
| --- | --- |
| 摇一摇，或短按顶键 | 从相机取最新一张 JPEG 并显影。还没配对时，短按顶键开始配对 |
| 空闲或深睡时短按白色上键 / 下键 | 离线看上一张 / 下一张，松手翻一张 |
| 取片或配对期间按下键 | 取消，等当前请求结束。新照片开始显影后不再取消 |
| 已配对时同时按住上下键约 0.6 s | 查询摇晃状态。升调为可用，降调为手动锁定，三声短音为临时暂停。短按顶键取片可结束临时暂停 |
| 长按顶键 2 s | 锁定或解锁摇晃。声音由高到低是锁定，由低到高是解锁 |
| 先按住下键，再按住顶键 3 s | 进入换机确认，30 s 无操作自动取消 |

| 声音 | 含义 |
| --- | --- |
| 短音一声 | 开始取片，可以停手 |
| 短音两声 | 配对成功，或预览已存好 |
| 取片等待约 8 秒后轻响一次 | 仍在处理，可按下键取消 |
| 长音两声 | 电量过低，请充电 |
| 长音一声 | 没有新照片，屏幕不变 |
| 三声同音 | 取片失败，检查相机和蓝牙后按顶键重试 |
| 三声逐级降低 | 配对失效，按换机流程重新配对 |
| 一声低音 | 取消，保留原照片 |

### TF 卡相册

使用已有 FAT32 文件系统的 TF 卡。固件不会自动格式化，也不支持 exFAT。等设备休眠后再插拔。取片只下载最新 JPEG 的 720×480 预览。先关热点、显影和定影，然后写卡并卸载，成功后才响两声短音。此时请勿拔卡或断电。**只保存每次取到的照片**，连拍中没有取过的照片不会自动同步，RAW 文件也不下载。

- 电脑上打开卡根目录的 `SNAPSHAK`。例如 `00000001.JPG` 是未经重编码的相机预览，`00000001.SNP` 保存方向、画幅、落款和校验值。旧版保存的原尺寸 JPG 和同名 SNP 仍可翻页，原尺寸文件可能包含 GPS。请成对保留，照片按取片顺序编号。
- 关掉相机也能翻页。上键看较早的一张，下键看较新的一张。直接显示四灰阶定影，跳过显影动画。首尾不循环，换卡或没有有效位置时先看卡上最新一张。翻页后摇晃或按顶键仍然检查相机的新照片。
- 无卡、卡满或写入失败时照片照常显示。只响一声低长音，表示本次存档未确认成功。插入可用卡后，若相机最新 JPEG 仍是这一张，按顶键可补存，成功时响两声，屏幕不变。升级后也可以这样补存上次取的照片。更早漏存的照片需从相机另行备份。

### 自适应相纸

2026-12-27，Sticky 已用 GR IV 完成六张新照片的取片和定影，覆盖四种画幅。12 步显影实测为 6.39–7.11 秒。[查看本轮真机记录](docs/真机测试记录.md)。

横幅把设备逆时针转 90° 看，竖幅和方片竖着看。照片白底居中。定影后在照片下方靠左显示城市、机型、光圈、快门和 ISO。缺项自动收起。城市按本张照片的 GPS 和内置的 95 个城市中心估算，覆盖范围有限。

首次出片前使用插画和文字引导。已有照片时，普通状态变化只用声音提示。低电时，照片下方的落款首行右侧会显示电池图标和「请充电」。静置时每两小时静默检查一次。电量过低时尝试取片或翻页会长响两声。具体阈值与无卡处理见[低电提醒](docs/P0交互.md#低电提醒)。详见[画面渲染](方案.md#画面渲染)。

30 s 没有操作就进入深睡，摇晃或按顶键取片，按上、下键唤醒翻页。串口会输出唤醒原因、摇晃强度、每步耗时和电量。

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

```bash
tests/interaction/run.sh
```

依次检查显影、去边和排版，摇晃识别，相机取片和元数据解析，屏幕驱动的命令顺序，以及模拟按键、相机和电量的控制流程。都不能代替真机测试。相机测试依赖 IDF 构建安装的 ArduinoJson 头文件，也可设置 `ARDUINOJSON_DIR` 指向其 `src` 目录。给 `tests/snapshake_core/run.sh` 传入已有的工程外目录，即可导出 `city_portrait.pgm` 和 `city_landscape.pgm` 等模拟帧。

## 修改提示文字

文字是预先画好的点阵。改 `tools/caption_bitmaps.py` 里的文字后重新生成，需要 Pillow、rsvg-convert 和 Noto Sans SC Regular。插画源文件见 `tools/gr_iv.svg`。改动城市表时也要重新生成 Regular 字库：

```bash
python3 -B tools/print_bitmaps.py NotoSansSC-Regular.otf
python3 -B tools/intro_bitmaps.py NotoSansSC-Regular.otf
python3 -B tools/caption_bitmaps.py NotoSansSC-Regular.otf devices/reterminal-sticky/targets/examples/epd_hello/components/snapshake_core/src/snap_caption_data.c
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
