# 许世浩：BK7258 CP 内核适配、稳定性与 xTS 回归

> **分支建议**：`feature/g06-irq-tick-heap` / `feature/g06-xts-regression`  
> **提交格式**：`[bk7258_irq]`、`[xts]`、`[skill]`  
> **更新日期**：2026-12-20  
> **当前结论**：主机侧代码、CMake/Kconfig 接入、全量编译链接、静态检查、补丁可应用性和 CRC 封装自测已完成；**真机首次启动、串口、NSH、基础命令、`sleep 1` 和完整 `ostest` 已通过（`ostest_main: Exiting with status 0`）；10 次冷启动（10/10 成功）与 ≥30 分钟连续运行稳定性均已由操作者现场确认通过（原始串口日志未保存）。**
>
> **xTS 进展**：`cmocka_mm_test` 真机 8/8 通过；`cmocka_sched_test` 真机 16/16 通过；`cmocka_syscall_test` 首次真机 74 项运行、68 通过、6 失败（根因 `CONFIG_NAME_MAX=32` 小于测试文件名 33~35 字符），将 `CONFIG_NAME_MAX` 提高到 64 后重新编译、封装为 `work/package_cp_cmocka_v2` 并烧录复测，**复测 74/74 全部通过**（`logs/xts_cmocka_rerun.log`）。三项必测 xTS 均已真机通过。

## 1. 本模块交付内容

| 交付项 | 位置 | 状态 |
| :--- | :--- | :---: |
| BK7258 CP(CPU0) 内核适配补丁 | `patches/0001-vendor-beken-bk7258-cp-irq-tick-heap.patch` | 已完成 |
| NuttX 主机编译兼容补丁 | `patches/0002-nuttx-windows-build-and-net-header-compat.patch` | 已完成 |
| 主机侧 34/32 CRC 封装工具 | `tools/package_cp.py` | 已完成并自测 |
| 构建与静态检查日志 | `logs/` | 已保存 |
| xTS 必测结果表 | `xts_results.md` | 已建立；`ostest` 真机完整通过；`cmocka_mm` 8/8、`cmocka_sched` 16/16、`cmocka_syscall` 74/74（修复 `CONFIG_NAME_MAX=64` 后复测）均真机通过 |
| 真机启动、xTS、稳定性原始日志 | `logs/` | 已保存首次启动/NSH、完整 `ostest`、`cmocka_mm`、`cmocka_sched`、`cmocka_syscall` 首次失败日志与修复后复测日志（`xts_cmocka_rerun.log`）；10 次冷启动与 30 分钟稳定性由操作者确认通过（原始日志未保存） |

### 1.1 代码实现范围

补丁 1 基于 `vendor_beken` 的 P0 骨架提交 `f843935`，包含：

- `chips/bk7258/beken_vectors.c`：80 项向量表，保留 BootROM 魔数 `vector[64..65] = "BK7236\0\0"`。
- `chips/bk7258/beken_reset.S`、`beken_start.c`：复位入口、栈/MPU/cache 清理、看门狗关闭、`.data/.bss` 初始化、VTOR 和早期串口启动。
- `chips/bk7258/beken_irq.c`：NVIC 优先级/使能、CP ICU 路由位操作、RAM 向量表修复。
- `chips/bk7258/beken_timerisr.c`：CP 固定 32 kHz SysTick 时基，`CONFIG_ARM_SYSTICK` 被禁用。
- `chips/bk7258/beken_allocateheap.c`：堆从 `g_idle_topstack` 到 `_eheap`，硬上限 `0x2809f700`（`PWR_MNG`）。
- `chips/bk7258/beken_lowputc.c`、`beken_serial.c`：UART0 早期输出和 NuttX 中断驱动串口，115200 8N1，TX=GPIO11、RX=GPIO10。
- `boards/bk7258/bk7258-devkit/`：CMake/Kconfig、`defconfig`、链接脚本、板级最小初始化。

补丁 2 修复本机 NuttX 构建的两个兼容性问题：

1. `drivers/drivers_initialize.c`：仅在 `CONFIG_NET_USRSOCK_RPMSG_SERVER` 打开时包含 usrsock rpmsg 头文件，避免无网络配置时缺少 `net_sem_timedwait2` 声明。
2. `CMakeLists.txt`：Windows 宿主跳过依赖 `nm | grep | sort` shell 管道的 `System.map` 生成（`if(NOT CMAKE_HOST_WIN32)`），NuttX 自身 `nuttx.map` 仍正常生成。

> 本机 `work/nuttx` 原为 sparse checkout，缺少部分 `Kconfig`/`CMakeLists.txt`；已在本地补齐 sparse-checkout 路径并 `read-tree`，这是构建环境修复，不在上述源码补丁内。

## 2. 主机侧验证结果

| 检查项 | 结果 | 证据 |
| :--- | :---: | :--- |
| CMake/Kconfig 配置 | 通过，退出码 0 | `logs/cmake_configure_success.log` |
| 交叉编译与链接 | 通过，1098/1098 个目标，退出码 0 | `logs/build_full_success.log` |
| 镜像资源 | FLASH 168908 B / 1344 KiB（12.27%）；RAM 7848 B / 199424 B（3.94%） | 构建日志 |
| ELF/链接脚本静态检查 | 通过 | `logs/static_readelf.txt`、`logs/static_size.txt` |
| 向量表/BootROM 魔数检查 | 通过（80 项，`BK7236` 签名） | `logs/static_vectors.txt`、`logs/static_nm.txt` |
| 禁用符号检查 | 未链接 `arm_systick` / `arm_vectors` | `logs/static_checks_summary.txt` |
| 补丁可应用性 | 正向/反向 `git apply --check` 均退出码 0 | `logs/patch_apply_check.log` |
| CRC 34/32 封装自测 | 通过，且与参考 `encode()` 逐字节一致 | `logs/crc_package_success.log`、`logs/crc_package_manifest.json` |
| cmocka xTS 测试套件编译链接 | 通过，1263/1263 个目标，退出码 0；FLASH 438520 B（31.86%）、RAM 10696 B（5.36%） | `work/build_bk7258_cmocka/nuttx.bin` |
| `CONFIG_NAME_MAX` 修复生效 | `build/.config` 与 `include/nuttx/config.h` 均为 64 | `logs/xts_cmocka_syscall_fix_note.md` |

关键静态结果：

```text
.vectors       0x02010000  size 0x140  align 512
.ram_vectors   0x2806ec00  size 0x140  align 512
.data          0x2806ed40  size 0x364
.bss           0x2806f0b0  size 0x19f8
_ebss          0x28070aa8
_eheap         0x2809f700  (PWR_MNG boundary)
initial MSP    0x280712a8
reset vector   0x02010b51
vector[64..65] 0x32374b42, 0x00003633  ("BK7236\0\0")
```

### 2.1 复现构建（不依赖本机绝对路径）

在仓库根目录设置 `WORK` 和本机 SDK 工具链路径后执行：

```powershell
$WORK = (Resolve-Path 'work').Path
$env:PATH = "$WORK\pydeps\bin;<SDK_TOOLS>\arm-none-eabi-gcc\14.2.1\bin;<SDK_TOOLS>\cmake\3.30.2\bin;<SDK_TOOLS>\ninja\1.13.2;$env:PATH"
$env:PYTHONPATH = "$WORK\pydeps"
$env:srctree = "$WORK\nuttx"

cmake -S "$WORK\nuttx" -B "$WORK\build_bk7258_final" -G Ninja `
  -DKCONFIGLIB="$WORK\pydeps\bin\olddefconfig.exe" `
  -DBOARD_CONFIG="$WORK\vendor_beken\boards\bk7258\bk7258-devkit\configs\nsh" `
  -DNUTTX_APPS_DIR="$WORK\apps"

cmake --build "$WORK\build_bk7258_final" -j 8
```

> 需要 Python `kconfiglib`（本机放在 `work/pydeps`，未修改系统 Python）。配置参数 `BOARD_CONFIG` 必须是配置目录，不是 `defconfig` 文件。

## 3. 板端封装与验收

### 3.1 已知硬件/分区约束

| 项目 | 当前假设或记录 | 状态 |
| :--- | :--- | :---: |
| 开发板 | Agora ConvoAI Device Kit R1 V1.1 | 待以实板丝印复核 |
| 主控 | BK7258QN88616，CP(CPU0) + AP(CPU1/CPU2)，Cortex-M33/Armv8-M | 待实板复核 |
| 串口 | CH340，UART0，115200 8N1，无流控；TX=GPIO11，RX=GPIO10 | 串口通信已实板验证（COM6，115200 8N1）；TX/RX 引脚映射待复核 |
| 时钟 | XTAL 26 MHz；CP SysTick 固定 32 kHz | 待实板复核 |
| CP SRAM | `0x2806ec00`–`0x2809f700`，严禁越过 `PWR_MNG` | 链接脚本已限制 |
| CP 应用分区 | Flash `0x00011000`，1428 KiB；XIP `0x02010000` | 已实板烧录并从 `0x00011000` 启动验证 |
| 禁止擦写区 | `primary_bootloader` `0x00000000`、`easyflash` `0x007fa000`、`easyflash_ap` `0x007fc000`、`sys_rf` `0x007fe000`、`sys_net` `0x007ff000` | 必须遵守 |

### 3.2 生成可烧录镜像

**禁止把裸 `nuttx.bin` 直接写到 `0x00011000` 或 `0x00000000`。** 先用模块工具做 34/32 CRC 封装：

```powershell
python tools/package_cp.py `
  --input <build>/nuttx.bin `
  --out <package-out>
```

输出：

- `<package-out>/bk7258_cp_app_crc.bin`：写入 Flash 物理偏移 `0x00011000` 的 CP 应用镜像。
- `<package-out>/manifest.json`：记录偏移、大小、SHA-256、向量表校验和 CRC 参数。

本次主机自测产物（未提交二进制）：原始 `nuttx.bin` 168908 B，编码后 179486 B，编码 SHA-256 为 `1ee6efe994dd82f23973e02ec328b41261c8ccf2726d166ea63a196f733cae3a`。重编后 SHA-256 可能变化，以新生成的 `manifest.json` 为准。

2026-12-20 xTS 验证镜像（未提交二进制）：`work/package_cp_cmocka_v2/bk7258_cp_app_crc.bin`。原始 `nuttx.bin` 438520 B（`0x6B0F8`），编码后 465936 B（`0x71C10`）；编码 SHA-256 为 `5e65ac31a8b9f33e4ba31720e517bd6163021a4b5094c6ee4313a2aeb33d6f1d`，原始 SHA-256 为 `63d8e942d5f9dd1603eb4e47c59389ed76b1eccc0d7aa40125bf300f69bed835`；写入 Flash 偏移 `0x00011000`，含 `cmocka_mm/sched/syscall` 三个测试且 `CONFIG_NAME_MAX=64`。烧录时 BKFIL 显示的文件起始地址应为 `0x00011000`。该镜像已于 2026-12-20 由操作者烧录并复测：`cmocka_syscall_test` 74/74、`cmocka_mm_test` 8/8、`cmocka_sched_test` 16/16 全部通过，原始串口输出见 `logs/xts_cmocka_rerun.log`。

2026-12-20 真机验证镜像（未提交二进制）：`work/package_cp_verify/bk7258_cp_app_crc.bin`。原始 `nuttx.bin` 309892 B，编码后 329290 B（`0x5064A`）；BKFIL 按 256 B 对齐后的文件长度为 `0x50700`，JAMCRC 为 `0xd83c6f0f`，编码 SHA-256 为 `29f0bfc37750392d0ad6477e61415cd07e143eea5eeafd24c23ecd6688ac6ef7`。BKFIL 日志显示 `Writing Flash OK` / `{All Finished Successfully}`，随后板子正常启动到 NSH。

### 3.3 上板步骤与实测记录（已执行）

实际烧录参数：

| 项目 | 值 |
| :--- | :--- |
| 烧录工具 | BKFIL V2.1.12.1（`bk_loader.exe` 2.1.12.1） |
| 串口 | CH340，`COM6` |
| 烧录文件 | `work/package_cp_verify/bk7258_cp_app_crc.bin` |
| Flash 起始地址 | `0x00011000` |
| BKFIL 文件长度 | `0x50700`（实际 329290 B，按 256 B 对齐） |
| BKFIL JAMCRC | `0xd83c6f0f` |
| 下载波特率 | `115200` |
| 烧录结果 | `WriteFlash ->pass`、`Writing Flash OK`、`{All Finished Successfully}` |
| 串口启动 | `COM6`，`115200 8N1`，进入 `NuttShell (NSH)` |

烧录日志在末尾扇区 `0x00061000` 出现过 `CheckCRC ->fail`，随后仍输出 `WriteFlash ->pass` 并成功启动 NSH；该地址对应文件末尾非 4K 对齐扇区，实测不影响启动。

安全约束不变：

1. 只选择 `bk7258_cp_app_crc.bin`，目标地址/偏移固定 `0x00011000`。
2. 禁止勾选整片擦除；禁止写入 Bootloader、`sys_rf`、`easyflash`、`easyflash_ap`、`sys_net`。
3. 禁止把裸 `nuttx.bin` 直接写入 Flash。
4. 烧录完成后关闭 BKFIL，再打开串口工具保存完整日志。

### 3.4 验收标准

主机侧已通过以下项目：CMake/Kconfig 配置、全量编译链接、ELF/向量/符号静态检查、补丁应用检查、CRC 封装自测。

真机验收通过需要同时满足：

- [x] 串口出现 NuttX 启动输出并进入 `nsh>`（已通过，`logs/board_boot_nsh.log`）。
- [x] 键盘输入有回显，`help` 返回命令列表（已通过；Builtin Apps 包含 `nsh`、`sh`、`ostest`）。
- [x] `uname -a`、`ps`、`free`、`uptime` 能执行并返回合理结果（已通过；`uname -a` 为 `NuttX 0.0.0 dd92bcf4-dirty Dec 20 2026 13:46:00 arm bk7258-devkit`）。
- [x] `sleep 1` 能正常等待并返回，说明调度 tick 工作（已通过）。
- [x] `ostest` 完整执行并返回 `nsh>`（真机完整通过；`user_main: Exiting`、`ostest_main: Exiting with status 0`，日志见 `logs/xts_ostest.log`；日志末尾未截到提示符，操作者已现场确认返回 `nsh>`）。
- [x] 连续 10 次冷启动均能进入 NSH（操作者现场确认 10/10 成功；原始日志未归档）。
- [x] 连续运行 ≥30 分钟无 HardFault、死机、异常复位（操作者现场确认通过；操作者已在终端观察到稳定运行，但终端关闭后原始日志未保存）。
- [x] 必测 xTS 项有原始日志并按 `xts_results.md` 记录：`ostest` 真机完整通过（`logs/xts_ostest.log`）。
- [x] `cmocka_mm_test` 真机 8/8 通过（`logs/xts_cmocka_mm.log`；复测见 `logs/xts_cmocka_rerun.log`）。
- [x] `cmocka_sched_test` 真机 16/16 通过（`logs/xts_cmocka_sched.log`；复测见 `logs/xts_cmocka_rerun.log`）。
- [x] `cmocka_syscall_test` 真机 74/74 通过：首次 74 项运行、68 通过、6 失败（`logs/xts_cmocka_syscall.log`，保留作失败证据）；将 `CONFIG_NAME_MAX` 由 32 提高到 64 并重编封装 `work/package_cp_cmocka_v2`（SHA-256 `5e65ac31…`）后烧录复测，`74 test(s) run.`、`[  PASSED  ] 74 test(s).`，复测日志 `logs/xts_cmocka_rerun.log`（`cmocka_syscall_test` 部分另存 `logs/xts_cmocka_syscall_rerun.log`）。

如果串口无输出，请提供：COM 口、完整串口日志、是否出现 HardFault、烧录工具及完整日志、板子当前固件状态。

## 4. 已知风险与限制

- 串口、SysTick 调度、堆和内核对象路径已由实板 NSH 启动、`sleep 1` 与完整 `ostest` 验证；UART/ICU/SysTick 寄存器级 ABI、看门狗关闭流程和 Secure/Non-Secure 状态仍待进一步复核。
- 本模块只实现 CP(CPU0) 的最小 NSH 启动骨架；不包含 AP(CPU1/CPU2)、PSRAM、网络、LCD、摄像头或其他外设驱动。
- 真机首次启动、NSH、基础命令、`sleep 1`、完整 `ostest`、`cmocka_mm_test`（8/8）、`cmocka_sched_test`（16/16）、`cmocka_syscall_test`（74/74，修复 `CONFIG_NAME_MAX=64` 后复测）均已通过；10 次冷启动（10/10 成功）与 ≥30 分钟稳定性已由操作者确认通过（原始串口日志未保存）；性能测试尚未执行，仍不能标记为全部通过。
- AI 辅助范围：本模块代码、补丁整理、构建/封装脚本和文档由 AI 辅助生成；已完成主机侧编译与静态检查，真机已完成首次启动、`ostest`、`cmocka_mm/sched/syscall`（8/8、16/16、74/74）、10 次冷启动和 ≥30 分钟稳定性验收；性能测试尚未执行，不能标记为全部通过。按团队规范，提交前需由许世浩本人逐行核验并补充真机原始日志。
