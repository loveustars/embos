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
