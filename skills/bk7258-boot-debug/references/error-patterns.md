# 已验证错误模式沉淀（按需载入）

> 记录原则：只收录**经本机/真机验证**的故障，每条必须含证据、根因与验证命令。

## E001：CH340 枚举成功但 `/dev/ttyUSB0` 被秒断开（Ubuntu 22.04）
- **现象**：`lsusb` 可见 `1a86:7523 QinHeng Electronics CH340 serial converter`，但 `/dev/ttyUSB0` 不存在。
- **证据**：`journalctl -k` 出现 `usbfs: interface 0 claimed by ch341 while 'brltty' sets config #1` 及 `ch341-uart ttyUSB0: ch341-uart converter now disconnected from ttyUSB0`。
- **根因**：系统预装的 `brltty` 通过 udev 误抢占 `1a86:7523` 串口设备。
- **修复**：`sudo apt remove -y brltty`，然后重新插拔开发板 USB。
- **验证**：`ls -la /dev/ttyUSB0 /dev/serial/by-id/` 应稳定出现对应节点。

## E002：`/dev/ttyUSB0` 存在但提示 `Permission denied`
- **现象**：普通用户打开串口失败。
- **证据**：`id` 输出中不含 `dialout`，或 `getent group dialout` 无当前用户名。
- **修复**：`sudo usermod -aG dialout "$USER"`，重新登录或执行 `newgrp dialout` 使组权限生效。
- **验证**：`id -nG | grep -w dialout` 返回匹配行。

## E003：`vendor/beken` 拉取后目录为空
- **现象**：`repo sync` 后 `vendor/beken/` 仅含 `.gitee`、`.github`。
- **根因**：`dev-ai-contest-2026` 分支上该仓库为空，BK7236N 参考代码位于 `trunk` 分支。
- **修复**：在 `$OPENVELA_DIR/vendor/beken` 下执行 `git fetch origin trunk && git checkout -b reference/trunk c5a79f67211b12837985786a8cca0d2ac4d40caf`。
- **验证**：`ls vendor/beken/chips/ vendor/beken/boards/` 存在目录。

## E004：厂商示例编译失败或 API 不匹配
- **现象**：`bk_solution_ai` 编译报符号/头文件缺失或 SDK 宏不匹配。
- **根因**：`bk_avdk_smp` 与 `bk_solution_ai` 标签不一致。
- **修复**：确认两个仓库使用完全相同的 release 标签（如 `release/v3.1.1.10`）。
- **验证**：两仓库 `git describe --tags --exact-match` 或 `git rev-parse --abbrev-ref HEAD` 一致。

## E005：BK7258 实板仍须保留 BootROM 魔数 `BK7236\0\0`
- **现象**：早期骨架假设 BK7258 须移除 BK7236N 魔数；实板验证时 BootROM / `bk_loader` 仍按 `BK7236` 识别芯片。
- **证据**：`bk_loader` 输出 `Current Chip is : BK7236`；PR #2 `beken_vectors.c` 保留 `vector[64..65] = "BK7236\0\0"` 成功启动进入 `nsh>`（`package_cp.py` 校验 `boot_signature_hex = 424b373233360000`）。
- **修复**：保持 `vector[64..65] = "BK7236\0\0"`，仅按 BK7258 `.map` 修正 Flash/SRAM/IRQ/UART 常量。

## E006：自定义示例已编译链接，但 NSH 提示 `command not found`
- **现象**：`lcd_demo` 编译进 `nuttx`，但 `nsh> lcd_demo rgb` 返回 `command not found`。
- **根因**：`.config` 中 `# CONFIG_BUILTIN is not set`，导致 `CONFIG_NSH_BUILTIN_APPS` 被静默丢弃。
- **修复**：在 `defconfig` 中显式同时开启 `CONFIG_BUILTIN=y` 与 `CONFIG_NSH_BUILTIN_APPS=y`。
- **验证**：`grep -E "CONFIG_BUILTIN=y|CONFIG_NSH_BUILTIN_APPS=y" .config` 均命中。

## E007：开启 `CONFIG_FS_PROCFS=y` 后启动无输出
- **现象**：`p1_poll` v2（仅新增 `CONFIG_BUILTIN=y`、`CONFIG_NSH_BUILTIN_APPS=y`、`CONFIG_FS_PROCFS=y`）烧录后串口无输出。
- **修复**：单变量移除 `CONFIG_FS_PROCFS=y` 后（v3），立即恢复 `nsh>` 与 `lcd_demo`。

## E008：单跑 CP 核时 `PUTAREA` 返回成功但 GC9D01 屏幕不亮
- **现象**：`nsh> lcd_demo rgb` 返回 `red t4_ioctl_us=1180000`，但实板屏幕全黑。
- **根因**：Agora ConvoAI Device Kit R1 V1.1 外部 3.3V LDO 由 `GPIO52`（`CONFIG_LDO3V3_CTRL_GPIO=52`）控制，原厂固件在 AP 核 `ap_main.c:144-148` 拉高；CP-only openVela 未拉高该脚导致屏未上电。
- **修复**：在 `bk7258_lcdspi_initialize()` 中拉高 `GPIO52` 并延时 `20 ms` 稳压。
- **验证**：`p1_poll` v4 烧录后双屏通电、主屏正常显示纯色与棋盘格（轮询基线 `1,250 ms/帧`）。

## E009：DMA 模式下进入 `bk7258_lcdspi_dma_begin()` 触发 HardFault
- **现象**：`p1_dma` v4–v6 跑 `lcd_demo checker` 时均崩溃（`addr2line` 定位 `gc9d01_putarea`）；v5/v6 加入 `1`/`2`/`3`/`4` 打点后精准停在 `12` 后 HardFault。
- **反证过程**：v6 将 `DMA(DMA_CH_SECURE)`/`DMA(DMA_CH_PRIV)` 提前到读 `DMACH(DMA_CTRL)` 之前，**仍然停在 `12`**，从而证伪“安全属性顺序”假设。
- **真正根因**：查实 `bk_avdk_smp/cp/include/soc/bk7258/dma_cap.h:22` 为 `#define SOC_DMA_CHAN_NUM_PER_UNIT 8`（BK7258 `DMA0` 仅有通道 **0..7**）；原 `Kconfig` 与 `p1-dma/defconfig` 硬编码 `CONFIG_BK7258_GC9D01_DMA_CHANNEL=11`，读 `DMACH(DMA_CTRL)` 直接越界访问 `0x45020300`。
- **修复**：将 `Kconfig` 改为 `range 0 7` / `default 7`，`p1-dma/defconfig` 改为 `CONFIG_BK7258_GC9D01_DMA_CHANNEL=7`（`p1_dma` v7）。
- **验证**：真机输出 `1234`，无 HardFault，`checker` **740 ms**、`rgb` 平均 **746.7 ms**（对比轮询 **1,250 ms**，**提速 1.69× / 耗时下降 40.8%**）。

## E010：V4L2 `VIDIOC_REQBUFS` 失败（多帧连续分配超单槽上限）
- **现象**：`bk_camtest single -f uyvy` 握手 `driver=GC2145 caps=0x4000001` 与 `S_PARM 1/20 rc=0` 均成功，但在 `REQBUFS` 返回失败。
- **根因**：NuttX `video_reqbufs` 一次调用 `alloc_buf(align, nbufs * bufsize)` 申请 `2 × 614,400 = 1,228,800 B`，而初版 `bk7258_camera_psram_alloc()` 限制了单次 ≤ `614,400 B`（单帧大小）。
- **修复**：将 `bk7258_camera_psram_alloc()` 改为覆盖完整 `5.4 MB` `PSRAM_MEM_SLAB_DISPLAY`（`0x60190000..0x60700000`）的 32 B 对齐分配器。
- **验证**：`p2_cam` v2 通过 `REQBUFS`、`mmap`、`STREAMON`、`DQBUF`，`bytesused=614400`，`stream -c 3 -q` 达成 `ok=3 error_flags=0 timeouts=0 fps=16.666`。

## E011：CP-only openVela 未初始化 PSRAM 导致摄像头像素全 `0`
- **现象**：`p2_cam` v2 `bk_camtest` 抓帧返回 `bytesused=614400` 且 `16.666 fps` 无超时，但 `Y min=0 max=0 mean=0.000 nonzero=0.000%`（无 HardFault）。
- **根因**：原厂 SDK 在 `driver_init()` 中调用 `bk_psram_init()`；openVela CP-only 未初始化 PSRAM 控制器时，读写 `0x60190000` 不触发 Fault 但恒读回 `0x00`。
- **修复**：按 `bk_avdk_smp`（`psram_driver.c` / `psram_hal.c` / `psram_ll_macro_def.h`）在 `bk7258_camera_plat.c` 中实现最小 `bk7258_psram_ensure_init()`（先探测读写，未就绪再拉起 `SYS_ANA_REG13` 1.95V LDO + `AHBP` + 80/120 MHz + `APS6408L`/`APS128XXO_OB9`/`W955D8MKY` 初始化）。
- **验证**：`p2_cam` v3 真机实测 `Y min=12 max=254 mean=104.488 nonzero=100.000%`，`[PASS] bk_camtest single`。

## E012：W7 `preview_e2e` 首次联调无输出且单帧耗时达 `5.89–7.00 s`
- **现象**：`preview_e2e` 与 `bk_camtest` 不一致（缺少 `O_NONBLOCK`、`V4L2_BUF_MODE_FIFO`、`S_PARM` 先于 `S_FMT`、`poll()` 超时及 `setvbuf(_IONBF)`），初版串口看似“卡死”且暗环境下中心像素偏暗。
- **修复**：对齐 `bk_camtest` 调用顺序并加入无缓冲逐阶段日志（`w7_e2e` v3）。
- **实测结果**：`f=1 bytes=614400 t1_t2=4220000us conv=1960000us lcd=820000us e2e=7000000us px0=0x0041`、`f=2 t1_t2=3120000us conv=1950000us lcd=820000us e2e=5890000us px0=0x0841`。软件 `UYVY→RGB565` 转换占用 **`1.95 s/帧`**，为下一阶段首要优化瓶颈。

## E013：副屏 `/dev/lcd1`（`QSPI1`）在启动阶段直接初始化导致静默
- **现象**：`w7_dual_lcd` v1/v2 在 `board_lcd_initialize()` 中直接访问 `QSPI1_BASE (0x46060000)`，烧录后串口无输出。
- **根因**：`QSPI1` 属于 `AHBP` 电源域（`sys_struct.h`：`pwd_ahbp=0x10[5]`、`qspi1_sd=0x0e[7]`、`qspi1_ds=0x0f[7]`、`qspi1_cken=0x0c[21]`），且需改为延迟初始化避免阻塞早期启动。
- **修复**：在 `bk7258_lcdspi1_initialize()` 中先唤醒 `AHBP`/`QSPI1` 内存与时钟，并在 `bk7258_gc9d01.c` 中将 `gc9d01_init_panel(true)` 改为首次打开/写入 `/dev/lcd1` 时延迟执行。
- **验证**：`ls /dev` 同时出现 `/dev/lcd0`、`/dev/lcd1`、`/dev/video0`；真机同时点亮并目视确认：`lcd0` 显示棋盘格（DMA `820 ms`），`lcd1` 显示蓝色（`QSPI1` 轮询）。

## E014：`preview_e2e` 实时数据正常（`Y=22/133/254`）但屏幕目视全黑
- **现象**：`preview_e2e 10` 返回 `Y=20/129/254`、`px0=0x9556 → 0x9d57`、`lcd=810 ms`，但实板 `lcd0` 用灯照仍全黑。
- **根因**：`board_lcd_initialize()` 默认将 `lcd0` 置为 `DISPLAY_OFF` 且 `GPIO25` 背光关闭；`preview_e2e_main.c` 漏调 `ioctl(lfd, LCDDEVIO_SETPOWER, 1ul)`。
- **验证**：先执行 `lcd_demo checker /dev/lcd0`（拉起 `DISPLAY_ON` + 背光）再跑 `preview_e2e 10`，**用户目视确认 `lcd0` 成功显示实时摄像头画面**；源码已补 `ioctl(lfd, LCDDEVIO_SETPOWER, 1ul)` 并去除慢速 960 B 整行拷贝。

## E015：`bk_loader` 频繁 `LinkCheck Timeout` 与软件烧录评估
- **现象**：CH340 `/dev/ttyUSB1` 下，`do_reset_signal` 无法稳定自动复位进 BootROM；经多轮对话调度或重试间隙按 `RST` 易错过 BootROM 下载窗口（数百 ms）。`921600` 下偶发 `Read last not aligned 4K Sector failed`。
- **缓解**：① 改用 `-b 460800`；② 直接在本地终端单次运行 `bk_loader` 并短按 `RST`（零往返延迟）。
- **已验证根治（方案 A，`reboot_dl` + `flash_soft.sh`）**：新增 NSH 命令 `reboot_dl`（打印 `REBOOT_DL_ARMED` 后延时 `200 ms`，向 `SOC_AON_WDT_REG_BASE (0x44000600)` 写 `0x5A000A`/`0xA5000A` 触发全芯片 AON 看门狗复位，同 `wdt_hal.c:109-110`），配合 `scripts/flash_soft.sh` 毫秒级关闭串口并拉起 `bk_loader -b 460800 -s 0x11000`。**真机实测零手按 `RST` 一次成功**：`Getting Bus... → Gotten Bus...` 仅 **`232 ms`**，总耗时 **`9.822 s`**，`Writing Flash OK`（`records/logs/flash_soft_verified_20261224.log`）。
- **备选方案（未启用）**：B. 利用现有 `ota` 分区（`0x00451000`, `3,196 KB`）做 XMODEM/串口自升级；C. 外接 SWD / CMSIS-DAP 调试器。
