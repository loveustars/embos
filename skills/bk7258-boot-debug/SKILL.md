---
name: bk7258-boot-debug
description: 定位 BK7258 DevKit 上 openVela（Apache NuttX）从复位入口到交互式 nsh> 之间的环境、烧录、早期串口、中断/时基与堆初始化故障。
---

# BK7258 DevKit openVela 启动排障 Skill

## 1. 触发与边界

### 1.1 触发情景
- 首次接入 BK7258 DevKit 开发板，需要确认宿主环境、CH340 串口、SDK 与 openVela 源码基线是否就绪。
- 烧录镜像后串口无任何输出、乱码、反复重启，或停留在 Bootloader / 早期标记（A/B/C）之间。
- 进入 `nx_start()` 后无法进入 `nsh>`，或进入 `nsh>` 后执行 `ps` / `free` / `sleep 1` 卡死、异常复位。
- 需要按课程规范输出可复现、区分“已实测 / 推断 / 未验证”的排障结论。

### 1.2 非适用边界
- **不适用**于 ESP32-S3-EYE 课题一的 XTensa 驱动调试。
- **不适用**于已稳定进入 `nsh>` 后的 LCD（GC9D01）、摄像头（GC2145/V4L2）、音频、Wi-Fi/BLE 或 SMP 多核优化。
- **不替代**物理现象确认：涉及屏幕亮灭、LED 状态、按键/接线变化等物理结果，必须由操作者实板目视确认。
- **不替代**真实硬件证据：未运行命令、未抓取串口日志、未核对 `.map` 或原理图前，不得给出“已通过”或臆测寄存器/IRQ/引脚值。

### 1.3 前置宣告要求
开始排障前，调用者必须先宣告以下变量（不得硬编码个人路径或密钥）：
- `OPENVELA_DIR`：openVela 工程根目录（默认环境变量或相对路径）
- `ARMINO_DIR`：厂商 `bk_avdk_smp` 与 `bk_solution_ai` 根目录
- `SERIAL_PORT`：串口设备节点（如 `/dev/ttyUSB0` 或 `/dev/serial/by-id/...`）
- `BAUD`：波特率（默认 `115200`）
- `BOARD_REV`：实板丝印与硬件版本
- `TARGET_STAGE`：当前目标阶段（`env` / `factory-log` / `early-abc` / `irq-tick` / `nsh` / `stability`）

---

## 2. 课程知识分层

### 2.1 主指令（本文件）
只保留高频决策流、安全门禁与验证命令，避免把长日志或芯片细节一次性塞入上下文。

### 2.2 按需载入的补充档（`references/`）
- [boot-chain-and-memory-checklist.md](./references/boot-chain-and-memory-checklist.md)：在排查 **启动无输出 / 链接脚本 / 内存越界 / BK7236N 迁移边界** 时按需载入。
- [error-patterns.md](./references/error-patterns.md)：在遇到 **CH340 断开、无权限、LFS 指针文件、SDK 版本错配、进入调度后死机** 时按需载入。

### 2.3 术语对齐
| 术语 | 本 Skill 约定含义 |
| :--- | :--- |
| **三态区分** | 严格区分「硬件具备」「厂商 SDK/出厂固件已实现」「openVela 真机已验证」，不可混用。 |
| **A/B/C 打点** | 不依赖堆/任务/完整串口驱动的底层字符输出：`A` = 汇编入口、`B` = 最小时钟与栈就绪、`C` = `nx_start()` 前。 |
| **冻结核/基线** | 单次实验只改一个变量；基线未通过前不叠加外设（LCD/摄像头/无线/SMP）。 |
| **RF 保护区** | 厂商 Flash 分区末尾的射频校准区及 Bootloader/通信核区域，烧录与链接脚本不得覆盖（具体偏移以实板 `.map`/分区表核实为准）。 |

---

## 3. 适配、烧录与除错工作流

### 3.1 冻结变数（必做）
每次定位前先锁定：
1. 源码版本：`openvela` 的 `version-lock.txt`、`vendor/beken` 参考提交、`bk_avdk_smp` 与 `bk_solution_ai` 必须为**相同 release 标签**。
2. 构建配置：记录当前 `defconfig`、工具链版本与构建命令。
3. 硬件连接：确认数据线、串口节点、供电状态，暂不接非必要外设。

### 3.2 分层定位顺序（自底向上，上一层未过不跳下一层）
1. **宿主与串口层**
   - 运行 `scripts/check_host_env.sh` 核查 OS、内存、磁盘、`git-lfs`、`repo`、`picocom`、`dialout` 组及串口节点。
   - 若 `lsusb` 可见 `1a86:7523`（CH340）但无 `/dev/ttyUSB*`，立即查 `journalctl -k` 是否被 `brltty` 抢占。
2. **厂商基线层**
   - 先抓取未改动出厂固件的完整启动日志（`$BAUD` 8N1），确认板卡供电、下载链路、双核启动顺序与分区布局。
   - 保留厂商工程 `.map` 作为地址与 RAM/Flash 边界的唯一对照基准。
3. **早期串口 A/B/C 层（上电无输出 5 步排查）**
   1. 镜像是否烧录到正确 Flash 偏移；
   2. Bootloader 是否跳转到链接脚本入口；
   3. 当前执行的是哪个 CPU 核；
   4. 栈指针（SP）与 SRAM/PSRAM 区间是否合法且未覆盖保留区；
   5. UART 时钟源、引脚复用、寄存器基址与波特率是否正确。
4. **中断、时基与堆层**
   - `C` 已输出但进调度后挂死时，依据异常寄存器、`PC`、`SP`、`.map` 和反汇编定位具体指令，再核对向量表、IRQ 编号、上下文保存、Tick 频率与堆边界。
5. **NSH 与稳定性层**
   - 最小成功证据：出现 `nsh>` 并可持续执行 `help`、`uname -a`、`ps`、`free`、`uptime`、`sleep 1`。
   - 运行 `scripts/check_serial_log.py` 对抓取日志做确定性判定。
   - 基础验收：连续冷启动 10 次 + 连续运行至少 30 分钟。

### 3.3 反证与回滚
- 每次补丁前提出**可被日志区分的假设**（反证条件：若某标记未出现/寄存器值不符，立即推翻当前假设）。
- 只做最小补丁，执行 `git status --short`、`git diff --check`、`git diff` 核验。
- 若新补丁导致退化（如原本能打印 `C` 退化为无输出），立即回滚到上一个可工作的 Git 提交或基线镜像，禁止在坏基线上叠加修改。

---

## 4. 工具、脚本与输出

### 4.1 确定性检查脚本（`scripts/`）
- `bash scripts/check_host_env.sh [SERIAL_PORT]`：检查 OS、RAM、磁盘、工具版本、`dialout` 组与串口设备（只读，无副作用）。
- `python3 scripts/check_serial_log.py <log_file>`：检查串口日志中是否出现早期打点（`A`/`B`/`C`）、`nsh>`、关键命令输出及常见异常关键词（`HardFault`/`BusFault`/`assert`/`panic`），输出标准化判定。
- `python3 scripts/verify_firmware_image.py <image.bin> [--raw] [--baud 460800]`：校验 `BK7236\0\0` 魔数（E005）、`primary_cp_app` 上限（`1428 KB`）、CRC 块对齐与 SHA-256，并输出安全烧录命令。
- `python3 scripts/check_defconfig.py <cmake_out/.../.config>`：确定性核查 `CONFIG_BUILTIN`（E006）、`CONFIG_FS_PROCFS`（E007）、`DMA0` 通道 `0..7`（E009）、`240 MHz` 下 `LOOPSPERMSEC` 与 `REQBUFS` 上限。
- `bash scripts/flash_safe.sh <firmware_crc.bin> [baudrate=460800]`：自动探测 `/dev/ttyUSB*`、前置镜像校验、**硬编码禁止 `--chip-erase`**、强制写 `0x00011000` 并落盘时间戳日志（E015）。
- `bash scripts/flash_soft.sh <firmware_crc.bin> [baudrate=460800]`：免按 `RST` 软件刷机尝试脚本（向 NSH 发 `reboot_dl` 触发 AON 看门狗复位后无缝拉起 `bk_loader`，同样禁止 `--chip-erase`）。
- `python3 scripts/probe_board.py --mode dev|lcd|cam|e2e [--log <file>]`：零外部依赖（仅标准库）自动探测串口并执行设备/双屏/摄像头/端到端预览自测。
- `python3 scripts/cold_boot_soak.py --reboots N --soak-minutes M --log <file>`：自动化执行 N 次 `reboot_dl` 全芯片复位重启验证与 M 分钟定时心跳拷机，输出原始串口日志与故障判定。
- `bash scripts/decode_hardfault.sh <nuttx_elf> <hex_addr...>`：批量调用 `arm-none-eabi-addr2line` 将 HardFault/Assert 地址翻译为函数名与 `file:line`。

### 4.2 标准化回报格式
每次排障回合按以下 5 项回报：
```markdown
- 当前层级与冻结版本：<env/factory-log/early-abc/irq-tick/nsh> | <commit/tag>
- 实测证据：<命令输出摘要、关键日志行号/原句>
- 根因判断（区分事实/推断）：<事实> / <待验证推断>
- 下一步最小动作：<单变量操作 + 反证条件>
- 需人工确认：<无 / 仅列出需要目视确认的物理现象>
```

### 4.3 安全与硬件保护提示
- **严禁盲擦整片 Flash**：烧录偏移与擦除范围必须对照厂商分区表，保护 Bootloader、通信核固件及 RF 校准区。
- **严禁照抄 BK7236N 常量**：`vendor/beken`（`trunk`）的 BK7236N 仅借鉴目录结构，启动地址、IRQ、时钟、引脚与预编译库不可直接套用。
- **严禁提交敏感信息**：日志、脚本和文档中不得保留本机密钥、账号或个人绝对路径。

---

## 5. 维护与迭代

### 5.1 版本绑定
| 项目 | 绑定基线（2026-12 课程版） |
| :--- | :--- |
| openVela 分支 | `dev-ai-contest-2026`（以实际 `version-lock.txt` 为准） |
| BK7236N 参考提交 | `vendor_beken` `trunk` @ `c5a79f67211b12837985786a8cca0d2ac4d40caf` |
| Beken SDK / AI 方案 | `bk_avdk_smp` 与 `bk_solution_ai` 同标签（如 `release/v3.1.1.10`） |
| 宿主环境 | Ubuntu 22.04 LTS (`x86_64`) |

### 5.2 错误沉淀与复用验证
- 每解决一个真实故障，在 `references/error-patterns.md` 追加一条（现象 → 证据 → 根因 → 修复 → 验证命令）。
- **验证要求（课程必做）**：在全新无上下文 AI 会话或由未参与原调试的成员实际调用本 Skill 复现至少 **1 个正常场景**和 **1 个异常/条件变化场景**，记录补充提示并迭代本文件。
- **推荐跨会话验证提示词（直接复制至全新会话）**：
  - 正常场景：`请仅依据 skills/bk7258-boot-debug/ 检查当前 BK7258 宿主环境与 w8_demo_soft 镜像安全性，并用 probe_board.py --mode dev 给出标准化 5 项回报。`
  - 异常场景：`假设某份 .config 中 CONFIG_BK7258_GC9D01_DMA_CHANNEL=11 且 CONFIG_FS_PROCFS=y，请仅依据 skills/bk7258-boot-debug/ 定位风险并给出最小修复与验证命令。`
