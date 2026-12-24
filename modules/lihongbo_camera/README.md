# 李宏博：GC2145 DVP 摄像头采集（`/dev/video0`）

> **分支**：`feature/g06-dvp-cp-platform`
> **提交格式**：`[gc2145]`、`[bk7258_dvp]`、`[bk_camtest]`  
> **核验原则**：严格区分「已实测通过 / 模拟与主机验证 / 待 P0 上板实测」，不虚构任何 openVela 真机日志。

---

**CP 集成状态**　已基于 `origin/main@b83fdae` 补齐平台强符号。默认未开放 DMA。只有板级完成 PSRAM 初始化、独占窗口预留并提供可验证的总线排空判据后，才可调用 `bk7258_camera_psram_set_ready(drained)`。详见 [CP 接线与寄存器核对](docs/README_P2_INTEGRATION.md#cp-平台核对与上板边界)。

## 1. 本模块目录结构

```text
modules/lihongbo_camera/
├── README.md                                  # 本说明：接口契约、合入步骤、验收状态与已知边界
├── src/                                       # 生产代码（按 openVela 目标路径组织）
│   ├── Kconfig.p2_fragment                    # 视频/芯片/板级 Kconfig 配置段
│   ├── apps/examples/bk_camtest/              # 最小 V4L2 采集自测程序（single/stream/neg/stress）
│   ├── apps/examples/bk_preview/              # W7 端到端单屏预览应用（640x480 UYVY -> 160x160 小端 RGB565）
│   ├── nuttx/drivers/video/gc2145.c           # GC2145 传感器驱动（imgsensor_ops_s + SDK 原始表）
│   ├── nuttx/include/nuttx/video/gc2145.h     # 传感器板级绑定接口
│   └── vendor/beken/
│       ├── chips/bk7258/bk7258_camera_plat.{c,h}  # CP 安全态平台实现与契约
│       ├── chips/bk7258/bk7258_psram.{c,h}        # CP 侧最小 PSRAM 初始化与自测模块（独立交付）
│       ├── chips/bk7258/bk7258_i2c_bitbang.c  # GPIO42/43 软件模拟开漏 I2C 下半部
│       ├── chips/bk7258/bk7258_dvp.c          # BK7258 YUV_BUF 纯 UYVY 接收端（imgdata_ops_s）
│       └── boards/bk7258/bk7258-devkit/src/bk7258_camera.c  # 上电、复位、pinmux、探测与 /dev/video0 注册
├── patches/
│   ├── 0001-bk7258_dvp-P2-YUV_BUF-I2C.patch   # 基于骨架 0001+0002 及 PR #2 导出的 vendor/beken 补丁
│   └── v4l2_cap.patch                         # 可选公共目录补丁（仅 CONFIG_BK7258_DVP 生效，修复 D4）
├── docs/                                      # 硬件核查清单、真机寄存器实测报告与团队交接文档
├── logs/                                      # 真实原始日志（真机出厂探底、sim:nsh、ARM/主机回归）
└── tests/                                     # 离线主机测试、模拟器合成帧源与检查脚本（不入板级构建）
```

---

## 2. 交付接口契约（供杜金泽整机预览接入）

> **特别提醒（对齐 P1 `/dev/lcd0` 与 `bk_preview`）**：经 SDK 源码与 2026-12-15 真机实测确认，GC2145 + `YUV_BUF` 纯 YUV 通路稳定输出为 **`640×480 UYVY @ 20 fps`**；同时 PR #1 的 `LCDDEVIO_PUTAREA` 期望**普通小端 RGB565**（驱动内部逐行转大端，应用层不再提前字节交换）。已交付的 `src/apps/examples/bk_preview/` 完成中心 **480×480** 裁剪、整数 **3:1** 缩放至 **160×160** 与定点 `UYVY → RGB565(LE)` 转换。

- **设备节点**：`/dev/video0`（标准 NuttX V4L2 接口，`V4L2_BUF_MODE_FIFO`）
- **实测与约定参数**：
  - 传感器：真实器件 `GC2145`（7-bit I2C 地址 `0x3C`，Chip ID `0xF0=0x21`、`0xF1=0x45` → `0x2145`，已在真机出厂固件实测 `auto detect success, dvp camera name:gc2145`）
  - 像素格式与分辨率：`V4L2_PIX_FMT_UYVY`（`U0 Y0 V0 Y1`）、`640×480`、默认 `20 fps`（1/20 s）
  - 单帧大小与缓冲：`614,400 B`（600 KiB）/ 帧，建议 **2–3 帧**，32 B 对齐且位于 DMA 可达的 PSRAM（与组长 `.map` 中 `PSRAM_SLAB_DISPLAY` `0x60190000–0x60700000` 吻合，真机实测 `EM_BASE` 轮转于 `0x60411F40 → 0x60669FE0 → 0x605D3FC0`）
  - 内存方式：优先 `V4L2_MEMORY_MMAP`（走 `bk7258_dvp.c` 的 `alloc_buf()` 32 B 对齐 PSRAM 分配）
- **T1 打点位置**：`bk7258_dvp.c` 在 `bk7258_yuvb_isr()` 观察到 `YUV_ARV` 中断时记录硬件 EOF 单调时间戳 `T1`（通过 `v4l2_buffer.timestamp` 透传给应用；Cache Invalidate 后发布时刻另存于 `dvp_s.published`）
- **前置防呆（对照手册 D1–D4）**：
  - [x] **D1（引脚与时钟防冲突）**：已核对源码并在 2026-12-15 真机出厂固件实测验证——相机 16 根脚（`GPIO27` XCLK、`GPIO28` RESET、`GPIO29–39` DVP、`GPIO42/43` 软件开漏 I2C、`GPIO49` POWER）与双屏单线 QSPI（`LCD0: 22/23/24/25/6/7`、`LCD1: 2/3/4/5/45`）零重叠；已明确红线：禁止切 QSPI0 四线（撞 GPIO27）、禁止启用 `DVP_DIAG_DEBUG`（撞 LCD1）
  - [x] **D2（真实探测与严格参数校验）**：`gc2145.c` 严格检查两次 I2C 事务与 ACK 校验 `0x2145`，失败即断电回滚；两半 `validate_frame_setting` 仅放行已验证的 `640×480 UYVY` 与编译期帧率，非法请求返回 `-EINVAL`（已在主机单测与 `sim:nsh` 回归通过，待 P0 上板实测 NACK 与色条）
  - [x] **D3（续帧与停流双状态机）**：`bk7258_dvp.c` 分离 `stream_state`（`OFF/RUNNING/STOPPING`）与 `buf_state`（`IDLE/ARMED/WRITING`）并递增 `generation` 代次；单次读取并 W1C `INT_STATUS`，错误优先于 EOF 并在下一 VSYNC 软复位；停流执行有界等待 + 硬件 `fence` + 隔离（已在主机状态机单测和 `sim:nsh` `stress` 10×5 + 300 ms 耗尽恢复验证，待 P0 上板实测）
  - [x] **D4（容量守卫与 Armv8-M D-Cache）**：纯 YUV 直写 `EM_BASE/EMR_BASE`（无需通用 DMA 描述符链），`set_buf()` 强制检查受检乘法、32 B 对齐、`size >= 614400` 与 PSRAM 可达性并故障封闭；入硬件前 `up_flush_dcache()`、写完后 `up_invalidate_dcache()`；配套可选 `patches/v4l2_cap.patch` 修复离线 `v4l2_cap.c` `is_bufsize_sufficient()` 恒返回 `true` 的问题

---

## 3. 合入与复现测试步骤

### 3.1 合入 vendor/beken

在 embos 根目录运行。以下顺序用于尚未应用任何 BK7258 补丁的 vendor 仓，已有 PR #2 时只应用最后一个补丁。PR #2 是裸 diff，整套请用 `git apply`。

```bash
root=$PWD
cam=$root/modules/lihongbo_camera
for patch in "$root"/patches/000[12]-*.patch \
  "$root"/modules/xushihao_kernel_xts/patches/0001-vendor-beken-*.patch \
  "$cam"/patches/0001-bk7258_dvp-P2-YUV_BUF-I2C.patch
do
  git -C "$OPENVELA_DIR/vendor/beken" apply --check --index "$patch" &&
  git -C "$OPENVELA_DIR/vendor/beken" apply --index "$patch" || break
done

cp "$cam/src/nuttx/drivers/video/gc2145.c" "$OPENVELA_DIR/nuttx/drivers/video/"
cp "$cam/src/nuttx/include/nuttx/video/gc2145.h" "$OPENVELA_DIR/nuttx/include/nuttx/video/"
cp -R "$cam/src/apps/examples/bk_camtest" "$OPENVELA_DIR/apps/examples/"
git -C "$OPENVELA_DIR/nuttx" apply -p2 --check "$cam/patches/v4l2_cap.patch"
```

通用视频驱动需按 [合入步骤](docs/README_P2_INTEGRATION.md#文件和合入步骤) 接入 NuttX 的 Kconfig、CMake 和 Make。板级选择 `boards/bk7258/bk7258-devkit/configs/p2-cam`。最后一条只检查可选的 V4L2 补丁。

### 3.2 本机回归

```bash
cd modules/lihongbo_camera
tests/host_portable/run.sh
tests/host_portable/replay.sh
NUTTX="$OPENVELA_DIR/nuttx" tests/host_portable/arm.sh
SDK_DIR="$HOME/armino/bk_avdk_smp" python3 tests/checks/tables.py
```

前两条只依赖仓库、Git、CMake、Python 3、clang 和 nm。ARM 检查使用锁定 NuttX 头文件与独立测试配置。SDK 比对需要锁定源码。各项结果如下。

## 4. 验收记录表（严格区分已实测与待 P0 上板项）

| 测试项 | 当前状态 | 结果 / 实测值 | 原始日志 |
| :--- | :---: | :--- | :--- |
| 主机 clang 五驱动编译链接与 MMIO 回归 | 通过 | 默认与插值时钟，分别验证迟到排空和 fail-stop | [host_cp.log](logs/host_cp.log) |
| 补丁重放和 CMake 源列表 | 通过 | PR #2 后直接应用，PR #1 三个显示核心文件前后叠加 | [patch_cp.log](logs/patch_cp.log) |
| Cortex-M33 目标文件 | 通过 | 测试配置下编译五个驱动、beken_ap 和 bk_camtest，未链接固件 | [arm_cp.log](logs/arm_cp.log) |
| GC2145 表及锁定源码 | 通过 | 585 + 40 + 四组 17 对 | [sdk_cp.log](logs/sdk_cp.log) |
| `bk_camtest` 模拟器全流程（`single`/`stream -q`/`stress` 10×5+耗尽恢复/`neg`） | **通过（`sim:nsh`）** | 42 条基线命令零参数警告；UYVY 单帧 614400 B、`Y=59..75 mean=68.812`、静默流 60/60 零超时；故障注入对照验证并恢复 | [logs/sim_baseline.log](./logs/sim_baseline.log)、[logs/sim_variant.log](./logs/sim_variant.log)、[logs/sim_fps_probe.log](./logs/sim_fps_probe.log) |
| 真机出厂固件硬件探底（GC2145 识别、16 引脚共存、YUV_BUF 与 PSRAM 实时像素） | **通过（真机出厂态）** | `auto detect success, dvp camera name:gc2145`；`SOC_ADDR_OFFSET=0`；`GLOBAL=3`、`CTRL=0x00080601`；实测 PSRAM 帧缓冲为 `UYVY` 并捕获 `SYS_CTRL` 差分 | [logs/realboard_probe_20261215.log](./logs/realboard_probe_20261215.log)、[docs/realboard_probe_20261215.md](./docs/realboard_probe_20261215.md) |
| openVela 真机 I2C 读取真实 Chip ID (`0x2145`) | **未测试（待 P0 上板）** | 需在 CP 固件确认供电、时序与安全域访问 | 待补 |
| openVela 真机 640×480 UYVY 单帧采集（`bk_camtest single -f uyvy`） | **未测试（待 P0 上板）** | 同上（另需实板红蓝色块复核 U/V 色度次序） | 待补 |
| openVela 真机连续取帧（`bk_camtest stream -q -f uyvy -r 20 -c 60`） | **未测试（待 P0 上板）** | 同上 | 待补 |
| openVela 真机反复启停、异常恢复与停止后不写已归还缓冲（`stress` / `neg`） | **未测试（待 P0 上板）** | 须先实测总线排空与缓冲隔离，再执行实板 `neg` | 待补 |

---

## 5. 已知边界与未覆盖项

1. **上板前置条件**　PR #2 尚未提供 PSRAM 初始化与写排空确认。默认分配返回 NULL，USERPTR 同样受保护。不能用 DEV_STATUS、固定延时或 CPU 屏障替代外设写完成证明；同时按 `records/11`（E008）结论，单测 P2 或联调固件须确保板级已先拉高外部 3.3V LDO 控制脚 `GPIO52`（延时 20 ms），再探测摄像头。
2. **公共目录补丁说明**：`patches/v4l2_cap.patch` 仅作为可选草案独立存放，未改动 `embos` 现有代码；其中针对 `USERPTR` 的长度与 32 B 对齐校验已严格隔离在 `#ifdef CONFIG_BK7258_DVP` 内，不影响其他板卡。
3. **色条与 U/V 复测**：锁定版本 `bk_avdk_smp` 未提供 GC2145 色条开关表，驱动未猜测寄存器，待上板时用红蓝色块实拍复核 U/V 次序与 PCLK 采样沿。
4. **未纳入范围**：JPEG/H264 硬件编码、通用 DMA 拷贝路径、SMP 多核并发、音频与 USB UVC 均不在本期 P2 验收范围内。
