# `cmocka_syscall_test` 6 项失败：根因与修复记录

- 日期：2026-12-20
- 首次真机镜像：`work/package_cp_cmocka/bk7258_cp_app_crc.bin`
  - 编码 SHA-256：`85314bff4683f79328537e0897c19ff87c391e96f5048b2729037fff067e4323`
  - 该镜像构建配置：`CONFIG_NAME_MAX=32`
- 首次真机日志：`logs/xts_cmocka_syscall.log`
  - `74 test(s) run.`
  - `[  PASSED  ] 68 test(s).`
  - 6 失败：`test_nuttx_syscall_close03`、`test_nuttx_syscall_fpathconf01`、`test_nuttx_syscall_truncate01`、`test_nuttx_syscall_write03`、`test_nuttx_syscall_symlink01`、`test_nuttx_syscall_symlink02`

## 失败现象

- `close03`：`ERROR: open test file fail !`（`close_test.c:146`）
- `fpathconf01`、`truncate01`：测试文件打开失败（同因）
- `write03`：`fd > 0` 断言失败（`write_test.c:140`，打开测试文件返回 -1）
- `symlink01`：`fd > 0` 断言失败（`symlink_test.c:58`）
- `symlink02`：`open test file fail !`（`symlink_test.c:92`）

## 根因

6 个用例创建的测试文件名长度为 33~35 字符：

| 用例 | 测试文件名 | 长度 |
| :--- | :--- | :---: |
| `close03` | `test_nuttx_syscall_close03_dir100` | 33 |
| `fpathconf01` | `test_nuttx_syscall_fpathconf01_file` | 35 |
| `truncate01` | `test_nuttx_syscall_truncate01_file` | 34 |
| `write03` | `test_nuttx_syscall_write03_file.wav` | 35 |
| `symlink01` | `test_nuttx_syscall_symlink01_tfile` | 34 |
| `symlink02` | `test_nuttx_syscall_symlink02_file` | 33 |

原构建 `.config` 中 `CONFIG_NAME_MAX=32`，`open(..., O_CREAT)` 因文件名超长返回 `-ENAMETOOLONG`，导致上述 6 项在创建/打开测试文件阶段失败；其余 68 项（文件名较短）全部通过。

## 修复

1. `work/vendor_beken/boards/bk7258/bk7258-devkit/configs/nsh/defconfig` 增加 `CONFIG_NAME_MAX=64`。
2. 注意：`work/nuttx/CMakeLists.txt` 仅在 `build/.config` 不存在时才从 defconfig 重新生成配置；旧 `.config` 存在时修改 defconfig 不会生效。因此把旧 `build/.config`（及 `.orig`/`.compressed`）移走后重新执行 `cmake -S work\nuttx -B work\build_bk7258_cmocka`。
3. 已确认：
   - `work/build_bk7258_cmocka/.config`：`CONFIG_NAME_MAX=64`
   - `work/build_bk7258_cmocka/include/nuttx/config.h`：`#define CONFIG_NAME_MAX 64`
4. 重新 `cmake --build work\build_bk7258_cmocka -j 8`：1263/1263 目标，退出码 0，FLASH 438520 B / RAM 10696 B，详见 `logs/xts_cmocka_build.log`。
5. 重新封装：`work/package_cp_cmocka_v2/bk7258_cp_app_crc.bin`
   - 大小：465936 B（`0x71C10`）
   - SHA-256：`5e65ac31a8b9f33e4ba31720e517bd6163021a4b5094c6ee4313a2aeb33d6f1d`
   - Flash 起始地址：`0x00011000`
   - manifest：`logs/crc_package_cmocka_v2_manifest.json`

## 复测步骤

1. BKFIL 只烧录 `work/package_cp_cmocka_v2/bk7258_cp_app_crc.bin`，起始地址 `0x00011000`，COM6，115200；不整片擦除、不写 Bootloader、不擦 `0x007fa000/0x007fc000/0x007fe000/0x007ff000`。
2. 烧录日志确认 `file_startAddr : 0x00011000`、`WriteFlash ->pass`、`Writing Flash OK`、`{All Finished Successfully}`。
3. 关闭 BKFIL，串口工具 COM6 115200 8N1 无流控，按 RESET，进入 `nsh>`。
4. 运行 `cmocka_syscall_test`，预期：`74 test(s) run.`、`[  PASSED  ] 74 test(s).`
5. 把完整串口输出保存为 `logs/xts_cmocka_syscall_rerun.log`；确认通过后把 `xts_results.md` 中 1.1.3 改为通过。
## 复测结果（2026-12-20，已通过）

- 烧录镜像：`work/package_cp_cmocka_v2/bk7258_cp_app_crc.bin`（SHA-256 `5e65ac31a8b9f33e4ba31720e517bd6163021a4b5094c6ee4313a2aeb33d6f1d`，起始地址 `0x00011000`）
- 复测命令：`cmocka_syscall_test`、`cmocka_mm_test`、`cmocka_sched_test`
- 复测结果：
  - `cmocka_syscall_test`：`74 test(s) run.` / `[  PASSED  ] 74 test(s).`（首次失败的 6 项全部通过）
  - `cmocka_mm_test`：`8 test(s) run.` / `[  PASSED  ] 8 test(s).`
  - `cmocka_sched_test`：`16 test(s) run.` / `[  PASSED  ] 16 test(s).`
- 原始串口日志：`logs/xts_cmocka_rerun.log`（8558 字节，212 行，SHA-256 `4cf549090c5386822cabf0daf9421130674b6940f94b52dd5fc3c31d2743bdca`）
- `cmocka_syscall_test` 部分另存：`logs/xts_cmocka_syscall_rerun.log`（第 1–154 行，SHA-256 `12a3a9f1918ac0d8ea0f6f12a87f49e5c99a2df528badde7dd808f3beeadf272`）
- 结论：`CONFIG_NAME_MAX=64` 修复有效，1.1.3 记为“通过（74/74）”。