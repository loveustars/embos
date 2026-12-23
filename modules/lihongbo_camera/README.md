# 李宏博：GC2145 DVP 摄像头采集（`/dev/video0`）

> **分支**：`feature/g06-dvp-gc2145-v4l2`  
> **提交格式**：`[gc2145]`、`[bk7258_dvp]`、`[bk_camtest]`  
> **核验原则**：严格区分「已实测通过 / 模拟与主机验证 / 待 P0 上板实测」，不虚构任何 openVela 真机日志。

---

## 1. 本模块目录结构

```text
modules/lihongbo_camera/
├── README.md                                  # 本说明：接口契约、合入步骤、验收状态与已知边界
├── src/                                       # 生产代码（按 openVela 目标路径组织，共 12 文件）
│   ├── Kconfig.p2_fragment                    # 视频/芯片/板级 Kconfig 配置段
│   ├── apps/examples/bk_camtest/              # 最小 V4L2 采集自测程序（single/stream/neg/stress）
│   ├── nuttx/drivers/video/gc2145.c           # GC2145 传感器驱动（imgsensor_ops_s + SDK 原始表）
│   ├── nuttx/include/nuttx/video/gc2145.h     # 传感器板级绑定接口
│   └── vendor/beken/
│       ├── chips/bk7258/bk7258_camera_plat.h  # P0 平台契约强符号头文件（TODO(P0) 清单）
│       ├── chips/bk7258/bk7258_i2c_bitbang.c  # GPIO42/43 软件模拟开漏 I2C 下半部
│       ├── chips/bk7258/bk7258_dvp.c          # BK7258 YUV_BUF 纯 UYVY 接收端（imgdata_ops_s）
│       └── boards/bk7258/bk7258-devkit/src/bk7258_camera.c  # 上电、复位、pinmux、探测与 /dev/video0 注册
├── patches/
│   ├── 0001-bk7258_dvp-P2-YUV_BUF-I2C.patch   # 基于组长 P0 补丁 0001+0002 导出的 vendor/beken 补丁
│   └── v4l2_cap.patch                         # 可选公共目录补丁（仅 CONFIG_BK7258_DVP 生效，修复 D4）
├── docs/                                      # 硬件核查清单、真机寄存器实测报告与团队交接文档
├── logs/                                      # 真实原始日志（真机出厂探底、sim:nsh、ARM/主机回归）
└── tests/                                     # 离线主机测试、模拟器合成帧源与检查脚本（不入板级构建）
```

---

## 2. 交付接口契约（供杜金泽整机预览接入）

> **特别提醒（对齐 `preview_test/preview_test.c`）**：当前 `preview_test.c` 使用 `320×240 RGB565` 模拟图；经 SDK 源码与 2026-12-15 真机实测确认，GC2145 + `YUV_BUF` 纯 YUV 通路无 320×240 / 直出 RGB565 表，实际稳定输出为 **`640×480 UYVY @ 20 fps`**。预览联调建议从 640×480 取中心 **480×480**，按整数 **3:1** 缩放至 **160×160** 并完成 `UYVY → RGB565(BE-swapped)` 转换。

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

### 3.1 补丁合入（基于组长 P0 `vendor/beken` 补丁）
```bash
# 1. 在 vendor/beken 仓顺序应用 P0 骨架与 P2 芯片/板级驱动补丁
git am /path/to/embos/patches/0001-bk7258-.map-P0-A-B-C.patch \
       /path/to/embos/patches/0002-bk7258-.data-.bss-Kconfig-CMake-defconfig.patch \
       /path/to/embos/modules/lihongbo_camera/patches/0001-bk7258_dvp-P2-YUV_BUF-I2C.patch

# 2. 合入通用传感器驱动与自测应用
cp modules/lihongbo_camera/src/nuttx/drivers/video/gc2145.c      "$OPENVELA_DIR/nuttx/drivers/video/"
cp modules/lihongbo_camera/src/nuttx/include/nuttx/video/gc2145.h "$OPENVELA_DIR/nuttx/include/nuttx/video/"
cp -R modules/lihongbo_camera/src/apps/examples/bk_camtest       "$OPENVELA_DIR/apps/examples/"

# 3. 可选：应用上层 D4 校验补丁（影响范围：仅 #ifdef CONFIG_BK7258_DVP 下的 UYVY/YUYV USERPTR 与 MMAP 下标校验）
git -C "$OPENVELA_DIR/nuttx" apply --check /path/to/embos/modules/lihongbo_camera/patches/v4l2_cap.patch
```

- **推荐 `defconfig` 增量**：在 `boards/bk7258/bk7258-devkit/configs/nsh/defconfig` 基础上开启 `CONFIG_I2C=y`、`CONFIG_I2C_BITBANG=y`（关闭 `CONFIG_I2C_BITBANG_NO_DELAY` 与 `CONFIG_SMP`）、`CONFIG_DRIVERS_VIDEO=y`、`CONFIG_VIDEO_STREAM=y`、`CONFIG_VIDEO_GC2145=y`、`CONFIG_BK7258_DVP=y`、`CONFIG_BK7258_CAMERA=y`、`CONFIG_BK7258_CAMERA_MMAP=y`、`CONFIG_EXAMPLES_BK_CAMTEST=y`、`CONFIG_VIDEO_REQBUFS_COUNT_MAX=4`、`CONFIG_NSH_MAXARGUMENTS=16`。
- 完整 `TODO(P0)` 对接项及实板 `SYS_CTRL` 寄存器差分见 [docs/BK7258_P2_团队交接与接口对齐文档.md](./docs/BK7258_P2_团队交接与接口对齐文档.md) 与 [docs/README_P2_INTEGRATION.md](./docs/README_P2_INTEGRATION.md)。

### 3.2 本机与离线验证命令
```bash
# A. 跨平台本机回归（macOS / Linux 均可直接运行，链接真实 gc2145.c + bk7258_i2c_bitbang.c + bk7258_camera.c）
clang -std=gnu11 -O2 -Wall -Wextra -Werror \
  -Imodules/lihongbo_camera/tests/host_portable/mock_inc \
  -Imodules/lihongbo_camera/src/nuttx/include \
  -Imodules/lihongbo_camera/src/vendor/beken/chips/bk7258 \
  modules/lihongbo_camera/tests/host_portable/host_verify.c \
  modules/lihongbo_camera/src/nuttx/drivers/video/gc2145.c \
  modules/lihongbo_camera/src/vendor/beken/chips/bk7258/bk7258_i2c_bitbang.c \
  modules/lihongbo_camera/src/vendor/beken/boards/bk7258/bk7258-devkit/src/bk7258_camera.c \
  -o /tmp/p2_host_verify && /tmp/p2_host_verify

# B. Ubuntu 编译机 ARM Cortex-M33 -Werror 语法检查、寄存器表核对、Linux 状态机单测与 sim:nsh 回归
# 详见 docs/README_P2_INTEGRATION.md 与 docs/bk_camtest_README.md（已留存 logs/p2_checks_results.log 与 logs/sim_baseline.log）
```

---

## 4. 验收记录表（严格区分已实测与待 P0 上板项）

| 测试项 | 当前状态 | 结果 / 实测值 | 原始日志 |
| :--- | :---: | :--- | :--- |
| ARM Cortex-M33 `-Wall -Wextra -Werror` 语法检查（5 个源文件 + 4 档 fps） | **通过（离线编译机）** | `arm-none-eabi-gcc 13.4.0`，0 Error / 0 Warning；GC2145 6 张 SDK 表逐对一致 | [logs/p2_checks_results.log](./logs/p2_checks_results.log) |
| 驱动状态机与跨平台主机单测（I2C/ID/回滚/GLOBAL=3/CTRL=0x00080601/D3/D4） | **通过（主机回归）** | Linux 状态机单测 + 本机 `clang` 真实驱动链接回归全通过；`git am` 基于 P0 0001+0002 零冲突 | [logs/p2_checks_results.log](./logs/p2_checks_results.log)、[logs/host_verify_20261221.log](./logs/host_verify_20261221.log) |
| `bk_camtest` 模拟器全流程（`single`/`stream -q`/`stress` 10×5+耗尽恢复/`neg`） | **通过（`sim:nsh`）** | 42 条基线命令零参数警告；UYVY 单帧 614400 B、`Y=59..75 mean=68.812`、静默流 60/60 零超时；故障注入对照验证并恢复 | [logs/sim_baseline.log](./logs/sim_baseline.log)、[logs/sim_variant.log](./logs/sim_variant.log)、[logs/sim_fps_probe.log](./logs/sim_fps_probe.log) |
| 真机出厂固件硬件探底（GC2145 识别、16 引脚共存、YUV_BUF 与 PSRAM 实时像素） | **通过（真机出厂态）** | `auto detect success, dvp camera name:gc2145`；`SOC_ADDR_OFFSET=0`；`GLOBAL=3`、`CTRL=0x00080601`；实测 PSRAM 帧缓冲为 `UYVY` 并捕获 `SYS_CTRL` 差分 | [logs/realboard_probe_20261215.log](./logs/realboard_probe_20261215.log)、[docs/realboard_probe_20261215.md](./docs/realboard_probe_20261215.md) |
| openVela 真机 I2C 读取真实 Chip ID (`0x2145`) | **未测试（待 P0 上板）** | 依赖 P0 `nsh>` 与 `bk7258_camera_plat.h` BSP 钩子实现后实测 | 待补 |
| openVela 真机 640×480 UYVY 单帧采集（`bk_camtest single -f uyvy`） | **未测试（待 P0 上板）** | 同上（另需实板红蓝色块复核 U/V 色度次序） | 待补 |
| openVela 真机连续取帧（`bk_camtest stream -q -f uyvy -r 20 -c 60`） | **未测试（待 P0 上板）** | 同上 | 待补 |
| openVela 真机反复启停、异常恢复与停止后不写已归还缓冲（`stress` / `neg`） | **未测试（待 P0 上板）** | 须先完成 P0 `bk7258_camera_yuv_idle()` / `fence()` 再执行实板 `neg` | 待补 |

---

## 5. 已知边界与未覆盖项

1. **P0 强符号依赖（阻塞实板链接）**：`bk7258_camera_plat.h` 中的 GPIO/pinmux、CIS AUXS、`yuv_on/off`、`BK7258_IRQ_YUVB`（外部源 58 Group1 映射）、PSRAM 分配与 **`bk7258_camera_yuv_idle()` / `fence()`** 需待 P0 内核与板级就绪后对接；实板已验证 `DEV_STATUS +0x0C` 运行态读 `0`，不能直接作为空闲判据。
2. **公共目录补丁说明**：`patches/v4l2_cap.patch` 仅作为可选草案独立存放，未改动 `embos` 现有代码；其中针对 `USERPTR` 的长度与 32 B 对齐校验已严格隔离在 `#ifdef CONFIG_BK7258_DVP` 内，不影响其他板卡。
3. **色条与 U/V 复测**：锁定版本 `bk_avdk_smp` 未提供 GC2145 色条开关表，驱动未猜测寄存器，待上板时用红蓝色块实拍复核 U/V 次序与 PCLK 采样沿。
4. **未纳入范围**：JPEG/H264 硬件编码、通用 DMA 拷贝路径、SMP 多核并发、音频与 USB UVC 均不在本期 P2 验收范围内。
