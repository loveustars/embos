# 许世浩模块 xTS 必测结果表

> **更新日期**：2026-12-20  
> **当前结论**：主机侧 CMake/Kconfig、全量编译链接、静态检查、补丁应用检查和 CRC 封装自测已通过；**真机首次启动、串口、NSH、`help`、`uname -a`、`ps`、`free`、`uptime`、`sleep 1` 和完整 `ostest` 已通过（`ostest_main: Exiting with status 0`）；10 次冷启动（10/10 成功）与 ≥30 分钟连续运行稳定性均已由操作者现场确认通过（原始串口日志未保存）。xTS 必测三项全部真机通过：`cmocka_mm_test` 8/8、`cmocka_sched_test` 16/16、`cmocka_syscall_test` 74/74（修复 `CONFIG_NAME_MAX=32→64` 后复测通过）；性能测试尚未执行。**

## 1. 主机侧前置验证（不属于 xTS 功能测试）

| 编号 | 检查项 | 命令/配置 | 结果 | 原始日志 | 备注 |
| :---: | :--- | :--- | :---: | :--- | :--- |
| H.1 | CMake/Kconfig 配置 | `bk7258-devkit/configs/nsh/defconfig` | 通过 | `logs/cmake_configure_success.log` | 退出码 0 |
| H.2 | 交叉编译与链接 | `cmake --build <build> -j 8` | 通过 | `logs/build_full_success.log` | 1098/1098 个目标，退出码 0 |
| H.3 | ELF/向量/符号静态检查 | `readelf` / `size` / `nm` / 向量解析 | 通过 | `logs/static_checks_summary.txt`、`logs/static_*.txt` | 未发现 `arm_systick`/`arm_vectors` |
| H.4 | 补丁应用检查 | `git apply --check` 正反向 | 通过 | `logs/patch_apply_check.log` | 两份补丁均退出码 0 |
| H.5 | 34/32 CRC 封装自测 | `python tools/package_cp.py ...` | 通过 | `logs/crc_package_success.log`、`logs/crc_package_manifest.json` | 与参考 `encode()` 逐字节一致 |
| H.6 | cmocka xTS 测试套件编译链接 | `cmake --build work/build_bk7258_cmocka -j 8` | 通过 | `logs/xts_cmocka_build.log` | 1263/1263 个目标，退出码 0；FLASH 438520 B（31.86%）、RAM 10696 B（5.36%） |
| H.7 | `CONFIG_NAME_MAX=64` 配置生效 | `Select-String build/.config`、`include/nuttx/config.h` | 通过 | `logs/xts_cmocka_syscall_fix_note.md` | `.config` 与 `config.h` 均为 64；封装后镜像 SHA-256 `5e65ac31a8b9f33e4ba31720e517bd6163021a4b5094c6ee4313a2aeb33d6f1d` |

## 2. 真机启动与基础功能验收（非 xTS 功能测试）

| 编号 | 测试项 | 命令/配置 | 结果 | 原始日志 | 备注 |
| :---: | :--- | :--- | :---: | :--- | :--- |
| B.1 | 串口启动并进入 NuttShell | `COM6`，`115200 8N1`，复位启动 | 通过 | `logs/board_boot_nsh.log` | 出现 `NuttShell (NSH)` 与 `nsh>`；该粘贴日志从 NSH 开始，未包含更早的 BootROM/bootloader 输出 |
| B.2 | `help` 与内置命令 | `help` | 通过 | `logs/board_boot_nsh.log` | 可见 `ps`、`free`、`ostest`；Builtin Apps 为 `nsh`、`sh`、`ostest` |
| B.3 | 内核版本与构建时间 | `uname -a` | 通过 | `logs/board_boot_nsh.log` | `NuttX 0.0.0 dd92bcf4-dirty Dec 20 2026 13:46:00 arm bk7258-devkit` |
| B.4 | 任务、堆与运行时间 | `ps` / `free` / `uptime` | 通过 | `logs/board_boot_nsh.log` | `ps` 显示 PID 0 IDLE 与 PID 2 `nsh_main`；`free` 为 total 187232 / used 9800 / free 177432；`uptime` 为 00:00:14 |
| B.5 | 调度 tick 与 `sleep 1` | `sleep 1` | 通过 | `logs/board_boot_nsh.log` | 正常等待并返回 `nsh>` |
| B.6 | 连续 10 次冷启动 | 复位/重新上电 10 次 | 通过（操作者确认 10/10） | 无（原始日志未归档） | 操作者现场确认连续 10 次冷启动均进入 `nsh>` |
| B.7 | 连续运行 ≥30 分钟 | 保持运行并记录 | 通过（操作者确认） | 无（终端已关闭，原始日志未保存） | 操作者现场确认连续运行 ≥30 分钟无 HardFault、死机、异常复位 |

## 3. xTS 必测结果表（真机）

| 编号 | 测试项 | Kconfig / 命令 | 结果 | 原始日志 | 备注 / 失败原因 |
| :---: | :--- | :--- | :---: | :--- | :--- |
| 1.1.1 | 系统内存管理（`cmocka_mm_test`） | `CONFIG_TESTING_CMOCKA=y`、`CONFIG_TESTS_TESTSUITES=y`、`CONFIG_CM_MM_TEST=y` | 通过（8/8） | `logs/xts_cmocka_mm.log`；复测 `logs/xts_cmocka_rerun.log` 第 155–176 行 | 真机运行 `cmocka_mm_test`：`nuttx_mm_test_suites: 8 test(s) run.`、`[  PASSED  ] 8 test(s).`；`CONFIG_NAME_MAX=64` 复测镜像上再次通过 |
| 1.1.2 | 系统调度（`cmocka_sched_test`） | `CONFIG_TESTING_CMOCKA=y`、`CONFIG_TESTS_TESTSUITES=y`、`CONFIG_CM_SCHED_TEST=y` | 通过（16/16） | `logs/xts_cmocka_sched.log`；复测 `logs/xts_cmocka_rerun.log` 第 177–212 行 | 真机运行 `cmocka_sched_test`：`nuttx_sched_test_suites: 16 test(s) run.`、`[  PASSED  ] 16 test(s).`；`CONFIG_NAME_MAX=64` 复测镜像上再次通过 |
| 1.1.3 | 系统调用（`cmocka_syscall_test`） | `CONFIG_TESTING_CMOCKA=y`、`CONFIG_TESTS_TESTSUITES=y`、`CONFIG_CM_SYSCALL_TEST=y`、`CONFIG_NAME_MAX=64` | 通过（74/74） | `logs/xts_cmocka_syscall_rerun.log`（完整复测 `logs/xts_cmocka_rerun.log` 第 1–154 行）；首次失败 `logs/xts_cmocka_syscall.log` | 首次镜像（`CONFIG_NAME_MAX=32`）74 运行、68 通过、6 失败（`close03`、`fpathconf01`、`truncate01`、`write03`、`symlink01`、`symlink02`），均因测试文件名 33~35 字符超过 `NAME_MAX` 打不开测试文件。提高 `CONFIG_NAME_MAX` 到 64 重编封装 `work/package_cp_cmocka_v2` 后复测：`74 test(s) run.`、`[  PASSED  ] 74 test(s).`，详见第 6 节 |
| 1.1.4 | 内核 `ostest` | `CONFIG_TESTING_OSTEST=y` | 通过（真机完整执行） | `logs/xts_ostest.log` | `user_main: Exiting`、`ostest_main: Exiting with status 0`；全文未见 `FAIL/ERROR/ASSERT/PANIC/ABORT`；`spinlock`/`rspinlock`/`seqcount` 均执行完成；日志末尾未截到最终 `nsh>` 提示符，操作者已现场确认返回 `nsh>` |
| 1.1.6 | 内核内存测试 | 待真机确认 | 未执行 | 无 | 当前镜像未编入对应测试；`free` 与 `ostest` 内存统计仅作间接证据 |
| 2.1.x | 性能测试（按课题相关项） | 待真机确认 | 未测试 | 待补 | 需真机稳定运行后测量 |
| 3.1.x | 稳定性测试 | 10 次冷启动 + ≥30 分钟连续运行 | 通过（操作者确认） | 操作者确认（10 次冷启动 + 30 分钟） | 10 次冷启动全部成功，连续运行 ≥30 分钟稳定；原始串口日志未保存 |

## 4. 真机日志命名约定与当前状态

| 文件 | 内容 | 状态 |
| :--- | :--- | :---: |
| `logs/board_boot_nsh.log` | 首次上电至 `nsh>`，含 `help` / `uname -a` / `ps` / `free` / `uptime` / `sleep 1` | 已保存；日志从 `NuttShell (NSH)` 开始 |
| `logs/xts_ostest.log` | `ostest` 完整原始输出（`ostest_main: Exiting with status 0`） | 已保存；真机完整通过 |
| `logs/xts_ostest_partial.log` | 早期 `ostest` 部分输出（截至 `spinlock test`） | 已保存（历史部分日志，已被完整日志取代） |
| `logs/board_coldboot_10x.log` | 10 次冷启动记录 | 原始日志未归档；操作者已确认 10/10 成功 |
| `logs/board_uptime_30min.log` | ≥30 分钟连续运行记录 | 终端已关闭，原始日志未保存；操作者已确认 30 分钟稳定通过 |
| `logs/xts_cmocka_mm.log` | `cmocka_mm_test` 真机原始输出（`CONFIG_NAME_MAX=32` 镜像） | 已保存；8/8 通过 |
| `logs/xts_cmocka_sched.log` | `cmocka_sched_test` 真机原始输出（`CONFIG_NAME_MAX=32` 镜像） | 已保存；16/16 通过 |
| `logs/xts_cmocka_syscall.log` | `cmocka_syscall_test` 首次真机原始输出（`CONFIG_NAME_MAX=32` 镜像） | 已保存；74 运行、68 通过、6 失败（保留作失败证据，不覆盖） |
| `logs/xts_cmocka_rerun.log` | `CONFIG_NAME_MAX=64` 镜像上依次运行 `cmocka_syscall_test` / `cmocka_mm_test` / `cmocka_sched_test` 的完整原始串口输出 | 已保存；74/74、8/8、16/16 全部通过；SHA-256 `4cf549090c5386822cabf0daf9421130674b6940f94b52dd5fc3c31d2743bdca` |
| `logs/xts_cmocka_syscall_rerun.log` | 上述复测日志中 `cmocka_syscall_test` 部分（第 1–154 行） | 已保存；74/74 通过；SHA-256 `12a3a9f1918ac0d8ea0f6f12a87f49e5c99a2df528badde7dd808f3beeadf272` |
| `logs/xts_cmocka_build.log` | `CONFIG_NAME_MAX=64` 重编构建日志尾部与产物哈希 | 已保存 |
| `logs/xts_cmocka_syscall_fix_note.md` | `cmocka_syscall_test` 6 项失败根因、修复与复测记录 | 已保存 |
| `logs/crc_package_cmocka_v2_manifest.json` | `package_cp_cmocka_v2` 封装清单（偏移、大小、SHA-256、CRC 参数） | 已保存 |

## 5. 判定规则

- 只有实际采集到对应串口原始日志，才允许把该项从“未测试 / 待真机验证”改为“通过”或“失败”。
- 失败项必须记录复现步骤、串口日志、HardFault/复位现象和初步根因。
- 不允许用主机编译通过替代 xTS 真机通过，也不允许补写未实际运行的日志。

## 6. `cmocka_syscall_test` 6 项失败根因与修复记录

| 项目 | 内容 |
| :--- | :--- |
| 首次运行镜像 | `work/package_cp_cmocka/bk7258_cp_app_crc.bin`（SHA-256 `85314bff4683f79328537e0897c19ff87c391e96f5048b2729037fff067e4323`，`CONFIG_NAME_MAX=32`） |
| 首次结果 | `74 test(s) run.` / `[  PASSED  ] 68 test(s).` / 6 失败 |
| 失败用例 | `test_nuttx_syscall_close03`、`test_nuttx_syscall_fpathconf01`、`test_nuttx_syscall_truncate01`、`test_nuttx_syscall_write03`、`test_nuttx_syscall_symlink01`、`test_nuttx_syscall_symlink02` |
| 失败现象 | `ERROR: open test file fail !`、`fd > 0`、`ERROR: test fail !`，均发生在创建/打开测试文件阶段 |
| 根因 | 6 个用例创建的测试文件名长度为 33~35 字符（`close03_dir100` 33、`fpathconf01_file` 35、`truncate01_file` 34、`write03_file.wav` 35、`symlink01_tfile` 34、`symlink02_file` 33），超过构建配置 `CONFIG_NAME_MAX=32`，`open(..., O_CREAT)` 因文件名超长失败 |
| 修复 | `vendor_beken/boards/bk7258/bk7258-devkit/configs/nsh/defconfig` 中 `CONFIG_NAME_MAX=64`；需移走旧 `build/.config` 后重新 `cmake` 配置才会从 defconfig 重新生成，已确认 `.config` 与 `include/nuttx/config.h` 均为 64 |
| 修复后构建 | `work/build_bk7258_cmocka/nuttx.bin`：438520 B（`0x6B0F8`），SHA-256 `63d8e942d5f9dd1603eb4e47c59389ed76b1eccc0d7aa40125bf300f69bed835`；1263/1263 目标，退出码 0 |
| 修复后镜像 | `work/package_cp_cmocka_v2/bk7258_cp_app_crc.bin`：465936 B（`0x71C10`），SHA-256 `5e65ac31a8b9f33e4ba31720e517bd6163021a4b5094c6ee4313a2aeb33d6f1d`，写入 Flash 偏移 `0x00011000` |
| 复测烧录 | BKFIL：COM6、115200、起始地址 `0x00011000`，`WriteFlash ->pass`、`Writing Flash OK`、`{All Finished Successfully}`（操作者现场执行） |
| 复测结果 | **通过**：`cmocka_syscall_test` `74 test(s) run.`、`[  PASSED  ] 74 test(s).`；同次复测 `cmocka_mm_test` 8/8、`cmocka_sched_test` 16/16 通过；原始串口输出 `logs/xts_cmocka_rerun.log`（SHA-256 `4cf549090c5386822cabf0daf9421130674b6940f94b52dd5fc3c31d2743bdca`） |