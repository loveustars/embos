# 拓展成果报告：OSD HUD、开机自启、仪表盘卡片 UI、480 MHz 核验与 OTA 架构设计

> **日期**：2026-12-24 ｜ **基线**：`w8_showcase`（sha256 `d268a879...44c1`，`265,438 B`）  
> **黄金回退备份**：`firmware/golden_w8_demo_soft/`（本地保留，`.gitignore` 已忽略，不上传 Git）

---

## 一、已真机验证并目视确认的拓展成果

### 1. 屏幕内 `5×7` 位图 OSD 实时 HUD（#2）
- 源码：`openvela/apps/examples/demo_suite/demo_osd.h`（零动态分配，仅 ~300 B 字模表）。
- 覆盖所有 6 个模式：实时显示模式编号、名称、`FPS`、画面平均亮度 `Y_mean`、双屏 DMA 通道状态，脱离串口即可直观展示性能。

### 2. 开机自动启动 `demo_suite --bg`（#3）
- 源码：`openvela/vendor/beken/boards/bk7258/bk7258-devkit/src/beken_ap.c`（`patches/0016`）。
- 关键设计：以 **`--bg`（仅实体按键模式）** 在后台启动（优先级 `90`、栈 `8192`），**不抢占串口 `stdin`**——既能上电免电脑独立演示，又保持 `nsh>` 与 `flash_soft.sh`（`reboot_dl`）100% 可用。
- 真机验证：用户已确认“**画面和按键都正常**”。

### 3. 轻量化仪表盘卡片与实时 FPS 折线图 UI（#5）
- 集成在 `demo_suite` **Mode 5**：
  - **`lcd0`**：`BK7258 OPENVELA` 标题卡、`CPU 240MHZ ICACHE` / `HEAP FREE xxxK` 状态卡、32 点滚动 **`FPS HISTORY` 柱状折线图**。
  - **`lcd1`**：`DEV STATUS OK`、`LCD0 DMA CH7 50FPS`、`LCD1 DMA CH6 50FPS`、`CAM GC2145 20FPS`、实时堆内存占比进度条。
- 相比引入完整 LVGL，该方案零额外内存开销（共用单 `51,200 B` 帧缓冲），适合 `271 KB` 紧张 SRAM 环境。

---

## 二、`480 MHz` 主频核验结论（#4）

核查 `bk_avdk_smp/cp/middleware/soc/bk7258/hal/sys_hal.c` 后确认硬件边界：
- 第 488 行：`sys_hal_cpu_clk_div_set(0, ckdiv_cpu0); // avoid the bus freq > 240m`
- 第 525 行：`// when cpu0 max freq 240m, it delay 10uS for voltage stability`
- **结论**：`CPU0`（CP 核）官方额定最高主频即为 **`240 MHz`**（`480 MHz` DPLL 供 AP 媒体核/外设时钟源使用）。因此我们**保持 `CPU0` 运行在安全的 `240 MHz`**，并通过 `I-Cache` + `QSPI 480M PLL` + 双路 `DMA0 (CH7+CH6)` 达成：
  - **`/dev/lcd0`**：**`20 ms`（`50.0 fps`，`62.5×`）**
  - **`/dev/lcd1`**：**`20 ms`（`50.0 fps`，`60.5×`）**
  - **`preview_e2e`**：**`50–70 ms`（`14.3–20.0 fps`，`~117×`）**

---

## 三、真·OTA 串口自升级架构设计（#6，方案留档）

由于 openVela 在 CP 核上为 **Flash XIP 执行**，且现有 `reboot_dl` + `flash_soft.sh` 已实现 **`211–232 ms` 免按 `RST` 全自动软件刷机（`9.4–9.8 s`）**，为避免未验证的在线擦写 XIP Flash 引发变砖风险，本轮不强行上板擦写 `0x00451000`，仅沉淀安全设计供后续迭代：

1. **安全分区边界**：仅允许写入 `ota` 分区 **`0x00451000..0x00770000`（`3,196 KB`）**，硬拒绝任何越界地址，严格保护 `primary_bootloader (0x00000000)`、`primary_cp_app (0x00011000)`、`sys_rf (0x007fe000)`。
2. **XIP 安全性**：Flash 控制器操作函数（`SOC_FLASH_REG_BASE = 0x44030000`、`op_sw`）与等待循环必须放入 SRAM（`.ramfunc`），并在关中断临界区内执行。
3. **传输与校验协议**：串口 XMODEM / 分块帧（`4 KB` 扇区对齐）→ 写入 `ota` → 逐块回读校验 CRC32 与整包 SHA-256 → 对接 `primary_bootloader` OTA 标志位后触发 `reboot_dl` 切换。
