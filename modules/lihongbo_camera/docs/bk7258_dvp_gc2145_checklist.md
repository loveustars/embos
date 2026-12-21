# BK7258 DevKit openVela 适配 · P2 GC2145 DVP 采集核查

目标板为 Agora ConvoAI Device Kit R1（PCB V1.1）。目标接口为 `/dev/video0`。D1 核对引脚与时钟，D2 核对器件与模式，D3 核对续帧与停止，D4 核对容量与 Cache 一致性。

## 1. DVP / I²C / XCLK 引脚、时钟、寄存器与中断

### 仓库路径与版本

`vela-vm` 的 Tailscale 节点 `ubuntu-2204` 有响应，SSH TCP/22 直连重试超时，经 Tailscale 转发也未收到 SSH banner。下表以课程留档核对历史路径，以实际下载的公开快照核对源码。当前远端路径、工作树、离线 NuttX 版本及远端报告落盘尚未在线核验。历史依据为本地 `BK7258/evidence/01_vm_env_and_toolchain.txt:L1,L16–L18`、`BK7258/evidence/04_bk7258_sdk_and_partitions.txt:L1–L8`。

| 预期远端路径 | 本次读取的源码 |
| --- | --- |
| `~/armino/bk_avdk_smp` | `398cab28b938e69ba2071a597daf00845dd080b6`，厂商 SDK 指定基线。[提交](https://github.com/bekencorp/bk_avdk_smp/commit/398cab28b938e69ba2071a597daf00845dd080b6) |
| `~/armino/bk_solution_ai` | `5e3ad9e818d3a3962eb45db23fd71b61238db5af`，包含 `projects/beken_genie`。[提交](https://github.com/bekencorp/bk_solution_ai/commit/5e3ad9e818d3a3962eb45db23fd71b61238db5af) |
| `~/armino/vendor_beken` | `c5a79f67211b12837985786a8cca0d2ac4d40caf`，参考 BK7236N 的目录组织。[提交](https://github.com/open-vela/vendor_beken/commit/c5a79f67211b12837985786a8cca0d2ac4d40caf) |
| `~/vela-opensource` | 课程离线 `nuttx/`、`apps/`、`vendor/template/` **[待离线树核对]**。当前用公开 NuttX `9eb6537886a576edf35402e72a410de4ec570b8c` 和 `vendor_template/dev` 说明接口与布局。[NuttX 提交](https://github.com/open-vela/nuttx/commit/9eb6537886a576edf35402e72a410de4ec570b8c) · [模板](https://github.com/open-vela/vendor_template/tree/dev) |

路径以仓库名为前缀。下表是工程的 SoC 侧映射；24-Pin FPC 的触点号、PCB 实际连线和电平 **[待原理图/实板确认]**。

### 摄像头引脚

| 信号 | 生效 GPIO / 功能 | 源码 |
| --- | --- | --- |
| I²C SCL | GPIO42，GPIO 软件时钟 | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L1538–L1541,L1636–L1640`，`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L46–L54,L698–L717` |
| I²C SDA | GPIO43，GPIO 软件数据 | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L1538–L1541,L1636–L1640`，`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L46–L54,L698–L717` |
| XCLK/MCLK | GPIO27，早期 `GPIO_DEV_JPEG_MCLK`，打开后 `GPIO_DEV_CLK_AUXS_CIS` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L49`，`bk_avdk_smp/ap/components/bk_dvp/src/dvp_common.c:L28–L31`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/gpio_map.h:L55` |
| PCLK | GPIO29，`GPIO_DEV_JPEG_PCLK` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L51` |
| HSYNC | GPIO30，`GPIO_DEV_JPEG_HSYNC` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L52` |
| VSYNC | GPIO31，`GPIO_DEV_JPEG_VSYNC` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L53` |
| D0 | GPIO32，`GPIO_DEV_JPEG_PXDATA0` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L54` |
| D1 | GPIO33，`GPIO_DEV_JPEG_PXDATA1` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L55` |
| D2 | GPIO34，`GPIO_DEV_JPEG_PXDATA2` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L56` |
| D3 | GPIO35，`GPIO_DEV_JPEG_PXDATA3` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L57` |
| D4 | GPIO36，`GPIO_DEV_JPEG_PXDATA4` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L58` |
| D5 | GPIO37，`GPIO_DEV_JPEG_PXDATA5` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L59` |
| D6 | GPIO38，`GPIO_DEV_JPEG_PXDATA6` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L60` |
| D7 | GPIO39，`GPIO_DEV_JPEG_PXDATA7` | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L61` |
| POWER | GPIO49，上电写高、关闭写低。板级禁用其 LCD_R1 复用 | `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L464–L466`，`bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L71`，`bk_solution_ai/components/video_engine/video_engine.c:L32–L36,L258–L263,L352–L355`，`bk_avdk_smp/ap/include/soc/bk7258/soc_debug.h:L24–L25` |
| RESET | GPIO28，解除复用后低→高。启动表原选 `GPIO_DEV_I2S1_MCLK`，音频初始化有复用风险 | `bk_solution_ai/components/video_engine/video_engine.c:L280–L283`，`bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L50`，`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1487–L1495` |
| PWDN | 模板 `0xFF`，项目仅覆盖 RESET，驱动跳过 PWDN。FPC 休眠信号的实际连线与拉电平 **[待原理图/实板确认]** | `bk_avdk_smp/ap/include/components/dvp_camera_types.h:L267–L277`，`bk_solution_ai/components/video_engine/video_engine.c:L265–L286`，`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1475–L1485` |

`CONFIG_GPIO_DEFAULT_SET_SUPPORT=y` 使 DVP 输入沿用板级表，XCLK 单独重映射。模板的 `scl_pin=0`、`sda_pin=1` 没有传入初始化。探测传总线 ID、baud 与 7-bit 模式，sensor 读写使用编译期相机总线 ID。ID 2 在统一层路由到 GPIO 模拟 I²C。实测优先看 GPIO42/43。证据 `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L464–L466,L1530`、`bk_avdk_smp/ap/include/components/dvp_camera_types.h:L267–L286`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1498–L1520`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_sensor_devices.c:L21–L59`、`bk_avdk_smp/ap/middleware/driver/i2c/i2c_unified.c:L175–L193,L221–L270`、`bk_avdk_smp/ap/include/soc/bk7258/i2c_cap.h:L22–L29`。

### 时钟、MMIO 与 IRQ

地址以常量加 `SOC_ADDR_OFFSET` 表示。SPE 为 0，另一分支为 `0x10000000`。IRQ 是厂商传给 NVIC 的外部中断号；P0 须核对安全域、核路由和 NuttX IRQ 宏口径。证据 `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L19–L28`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L30–L88`、`bk_avdk_smp/ap/middleware/driver/icu/interrupt_base.c:L34–L48`、`bk_avdk_smp/ap/middleware/arch/cm33/arch_interrupt.c:L25–L32,L79–L86`。

| 外设 | 时钟、地址、中断 | 源码 |
| --- | --- | --- |
| 相机总线 ID 2 | 目标 100 kHz，软件忙等。无专用 I²C 控制器或 NVIC IRQ。GPIO MMIO `0x44000400 + offset`。实际 SCL **[待原理图/实板确认]** | `bk_avdk_smp/ap/include/components/dvp_camera_types.h:L269–L275`，`bk_avdk_smp/ap/middleware/driver/i2c/i2c_unified.c:L175–L193`，`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L41–L70,L132–L163,L698–L717`，`bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L69` |
| 硬件 I²C 对照 | SDK ID0 `0x45850000 + offset`、IRQ6；ID1 `0x45860000 + offset`、IRQ14。GPIO42/43 支持硬件 I²C1 复用。如考虑改用，须验证总线复用和板上共享 | `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L91–L92`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L36,L44`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/gpio_map.h:L70–L71,L249–L250` |
| XCLK | 推荐 24 MHz，模板和 sensor 描述一致。CIS AUXS `cksel=3`、`ckdiv=19`，独立 gate。选择编码有源码证据，上游 PLL 的确切名称及引脚频率实测 **[待原理图/实板确认]** | `bk_avdk_smp/ap/include/components/dvp_camera_types.h:L286`，`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L1764–L1770`，`bk_avdk_smp/ap/components/bk_dvp/src/dvp_common.c:L28–L69`，`bk_avdk_smp/ap/middleware/driver/sys_ctrl/sys_video_driver.c:L161–L193`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/sys_hal.c:L2224–L2242` |
| DVP / YUV_BUF | `0x48020000 + offset`，IRQ58 `INT_SRC_YUVB` Group1。初始化开启 VIDP YUVBUF 电源、YUVBUF/H264 gate，并给出 CPU 480 MHz 投票。内部 `YUV_MCLK_DIV_3` 和外送 XCLK 分属不同配置 | `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L108`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L88`，`bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L49–L60,L85–L94,L112–L130`，`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1217–L1222` |
| 编码器 | JPEG `0x48000000 + offset`、IRQ25；H264 `0x480A0000 + offset`、IRQ46 | `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L106,L123`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L55,L76` |
| 通用 DMA | DMA0 `0x45020000 + offset`，SPE/非 SPE IRQ 11/0；DMA1 `0x45030000 + offset`，SPE/非 SPE IRQ 56/57。编码 FIFO 固定逻辑通道 8，即 DMA1 CH0。编码加 YUV 的复制通道动态分配。纯 YUV 由 YUV_BUF 直接写外存 | `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L74–L75`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L30,L41,L86–L87`，`bk_avdk_smp/ap/middleware/driver/general_dma/dma_driver.c:L90–L97,L217–L232`，`bk_avdk_smp/ap/include/soc/bk7258/dma_cap.h:L21–L22`，`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L237–L252,L1276–L1304,L1348–L1358,L1415–L1425` |
| LCD QSPI0/1 | QSPI0 `0x46040000 + offset`、IRQ20；QSPI1 `0x46060000 + offset`、IRQ42。两 ID 分别配置 gate 与源分频。GC9D01 的 SCK 设为 60 MHz，源 480 MHz，源分频字段 7，控制器分频字段 0 | `bk_avdk_smp/ap/include/soc/bk7258/reg_base.h:L117–L118`，`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/icu_map.h:L50,L72`，`bk_avdk_smp/ap/middleware/driver/qspi/qspi_driver.c:L148–L158,L274–L302,L314–L322`，`bk_avdk_smp/ap/components/bk_peripheral/src/lcd/spi/lcd_spi_gc9d01.c:L73–L91`，`bk_avdk_smp/ap/middleware/driver/lcd/lcd_spi_driver.c:L309–L334` |

### 《DVP vs SPI LCD 引脚与时钟冲突核查表》

工程启用双屏组件，当前 QSPI 单线，LCD 命令和刷新走 QSPI 分支，映射 DMA 发送像素。关闭 QSPI 刷新时，驱动有独立的 30 MHz SPI 初始化路径。证据 `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L603,L1253,L1505–L1509,L1788–L1797`、`bk_avdk_smp/ap/middleware/driver/lcd/lcd_spi_driver.c:L444–L466,L556–L591,L625–L638`。

| 核查项 | 当前占用与冲突条件 |
| --- | --- |
| LCD0 | QSPI0 SCK/CSN/IO0 为 GPIO22/23/24，DC GPIO7，RESET GPIO6，背光 GPIO25。单线不挂 IO1/2/3。两线会占 GPIO25 打到背光，四线会再占 GPIO26/27，GPIO27 撞相机 XCLK。证据 `bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/qspi_ll.h:L29–L34`、`bk_solution_ai/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:L21,L33–L43`、`bk_avdk_smp/ap/middleware/driver/qspi/qspi_driver.c:L59–L110`、`bk_avdk_smp/ap/components/bk_dvp/src/dvp_common.c:L28–L31`。 |
| LCD1 | QSPI1 SCK/CSN/IO0 为 GPIO2/3/4，DC GPIO5，RESET GPIO45。两线占 GPIO5，四线加 GPIO6/7，会撞两屏控制脚。证据 `bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/qspi_ll.h:L36–L41`、`bk_solution_ai/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:L33–L43`、`bk_avdk_smp/ap/middleware/driver/qspi/qspi_driver.c:L59–L110`。结构体 TE 字段为 0，SPI 打开只下发 RESET/DC。FPC TE 接线 **[待原理图/实板确认]**。证据 `bk_avdk_smp/ap/components/bk_display/src/spi/bk_display_spi_ctlr.c:L129–L133`。 |
| RGB LCD 候选复用 | GPIO42/43 启动表含 LCD_G2/B7，软件 I²C 取消该复用。GPIO49 的 LCD_R1 已禁用。切换 RGB LCD 时要重查相机 I²C 和电源控制。证据 `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h:L62–L71`、`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L712–L716`、`bk_solution_ai/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:L33–L44`。 |
| DVP 调试脚 | 默认关闭的 `DVP_DIAG_DEBUG` 会写 GPIO2/3/4/5、44/45/46，命中 LCD1 SCK/CSN/IO0/DC/RESET。T1 只能使用经确认的测试点或软件时间戳。证据 `bk_avdk_smp/ap/components/bk_dvp/include/dvp_private.h:L9–L46`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/qspi_ll.h:L36–L41`、`bk_solution_ai/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:L39–L43`。 |
| 时钟、DMA、PSRAM | CIS AUXS 与 LCD QSPI 分开编程；显示与采集均使用 CPU/PSRAM 投票，LCD 映射 DMA 动态分配，编码 DMA 固定 8。须统一资源管理并测双屏刷新时的丢帧和 PCLK **[待原理图/实板确认]**。证据 `bk_avdk_smp/ap/components/bk_dvp/src/dvp_common.c:L28–L74`、`bk_avdk_smp/ap/middleware/driver/qspi/qspi_driver.c:L274–L302`、`bk_avdk_smp/ap/middleware/driver/lcd/lcd_spi_driver.c:L152–L179`、`bk_avdk_smp/ap/components/bk_display/src/spi/bk_display_spi_ctlr.c:L239–L260`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L237–L252,L1561–L1565`。 |

**D1 结论。** 当前单线 QSPI 与摄像头占用的 GPIO 集合无直接重叠。切四线、启用 DVP 调试脚以及 GPIO28 的 RESET/I²S 复用是明确的风险点。

## 2. GC2145 传感器参数与模式

| 项目 | 源码结论 |
| --- | --- |
| 地址 | 7-bit `0x3C = 0x78 >> 1`。线上写字节 `0x78`、读字节 `0x79`。NuttX 应传 7-bit 地址并单独标明读写。证据 `nuttx/include/nuttx/i2c/i2c_master.h:L95,L239–L251`、 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L17–L38,L1778`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_sensor_devices.c:L21–L32,L49–L59`。 |
| Chip ID | `gc2145_detect()` 查 `0xF0→0x21`、`0xF1→0x45`，组合为 `0x2145`。`gc2145_detect_sensor()` 在匹配后返回描述。SDK 的读宏忽略返回码，低字节未初始化，模拟 I²C 包装固定回 OK。P2 应检查两次传输、ACK 和期望值，任何失败都不得注册该 sensor。实板 ID **[待原理图/实板确认]**。证据 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L17–L38,L1395–L1412,L1788–L1798`、`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L685–L696`。 |
| 上电顺序 | 工程先拉高 POWER。探测按 PWDN（有脚时高→低后延时 10 ms）、RESET（有脚时低→高后延时 10 ms）、开 XCLK、初始化 I²C、读 ID 执行。当前跳过 PWDN。代码没有提供独立的低脉宽或 XCLK 稳定等待。供电斜率、RESET 宽度和 XCLK 相对时序 **[待原理图/实板确认]**。证据 `bk_solution_ai/components/video_engine/video_engine.c:L258–L296`、`bk_avdk_smp/ap/include/components/dvp_camera_types.h:L276–L286`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1475–L1520`。 |
| 格式 | HSYNC/VSYNC 高有效，GC2145 为 YUV422 **YUYV**（Y0 U0 Y1 V0），页 0 初始化 `0x84=0x02`。YUVBUF 可配 YUYV/UYVY/YYUV/UVYY；该 GC2145 驱动无可选 UYVY 或直出 RGB565 模式。实板字节序和 PCLK 采样沿 **[待原理图/实板确认]**。证据 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L56–L96,L1764–L1776`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1217–L1247`。 |
| 分辨率 | 可调用模式为 **480×320、480×480、640×480、800×480、864×480、1280×720、1600×1200**。没有 160×120 或 320×240 分支，480×480 表内的 120/320 注释是裁切起点。未命中时 sensor 的 setter 只打印提示并返回 0，打开入口用 `ppi_cap` 拒绝。证据 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L781–L794,L1290–L1321,L1436–L1537,L1764–L1776`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L206–L222`。 |
| 帧率 | sensor 默认 20 fps，能力位 10/15/20/25/30。实际 fps 写表随宽度变化，640×480 有 15/20/25/30 fps 分支。工程传输配置为 640×480 H264，DVP 模板保留 30 fps。H264 属于编码输出。证据 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L1541–L1738,L1771–L1776`、`bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L1301–L1307`、`bk_solution_ai/components/video_engine/video_engine.c:L265–L282,L511–L524`、`bk_avdk_smp/ap/include/components/dvp_camera_types.h:L286–L290`。 |

**D2 起步。** 建议 **640×480 YUYV、20 fps**。每帧 614,400 B（600 KiB，紧密双字节像素）。应用取中央 480×480，按 3:1 缩到 160×160，并转 RGB565（LCD 一帧 51,200 B）。需要减少内存时试 480×480 YUYV（460,800 B），该宽度的 SDK 无独立 fps 分支，先实测再公告。用色条核对字节序、尺寸、步长、`sizeimage` 和 `bytesused`。证据 `bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L1290–L1330,L1464–L1474,L1541–L1742,L1764–L1776`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1289–L1302`、`bk_avdk_smp/ap/components/bk_peripheral/src/lcd/spi/lcd_spi_gc9d01.c:L73–L91`。

## 3. 厂商 DVP 采集调用链、连续收帧与停止

### 开机与数据通路

```text
beken_genie 视觉模式入口 bk_sconf_switch_ir_mode_handler [A]
└─ video_engine_init → video_engine_start → video_engine_camera_turn_on [B]
   └─ video_engine_dvp_camera_open [B]
      ├─ POWER 高 → 配置相机 → bk_camera_dvp_ctlr_new [B,C]
      └─ bk_camera_open → dvp_camera_ctlr_open → bk_dvp_open [C,D]
         ├─ dvp_camera_init → bk_dvp_detect [D]
         │  ├─ RESET/PWDN → 板级 DVP pinmux → dvp_camera_mclk_enable
         │  ├─ bk_i2c_init → sim_i2c_init → GPIO MMIO
         │  └─ bk_dvp_get_sensor_auto_detect → gc2145_detect_sensor
         │     └─ gc2145_detect → dvp_camera_i2c_read_uint8 → 模拟 I²C
         ├─ dvp_camera_init_device → 校验分辨率 [D]
         ├─ IMAGE_YUV → dvp_camera_yuv_mode → 配置整帧目的地址 [E]
         │  └─ bk_yuv_buf_init → HAL → LL，YUV_BUF 直接写外存
         ├─ IMAGE_MJPEG / IMAGE_H264 → 编码 FIFO → 通用 DMA [F]
         │  └─ 同时打开 IMAGE_YUV 时，增加 SM0/SM1 行块 DMA
         ├─ dvp_camera_register_isr_function → bk_yuv_buf_start [E,F]
         └─ sensor->init / set_ppi / set_fps → GC2145 I²C 写表 [G]
```

| 树节点 | 逐级证据 |
| --- | --- |
| A | `bk_solution_ai/components/bk_smart_config/src/core/bk_smart_config_core.c:L321–L351`。这是已定位到的视觉模式打开入口，项目启用视频引擎见 `bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L1301–L1307`。 |
| B | `bk_solution_ai/components/video_engine/video_engine.c:L161–L197,L236–L306,L451–L497,L511–L550`。 |
| C | `bk_avdk_smp/ap/components/bk_camera/src/bk_camera.c:L11–L29`、`bk_avdk_smp/ap/components/bk_camera/src/dvp/bk_camera_dvp_ctlr.c:L15–L43,L107–L146`。 |
| D | `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L188–L222,L357–L368,L1475–L1531,L1534–L1565,L1623–L1633`、`bk_avdk_smp/ap/components/bk_dvp/src/dvp_common.c:L28–L69`、`bk_avdk_smp/ap/middleware/driver/i2c/i2c_unified.c:L175–L193,L247–L270`、`bk_avdk_smp/ap/middleware/driver/i2c/sim_i2c_driver.c:L692–L717`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L1395–L1412,L1788–L1798`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_sensor_devices.c:L21–L32`。 |
| E | `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1197–L1304,L1431–L1472,L1635–L1684`、`bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L112–L135,L169–L205,L231–L237`、`bk_avdk_smp/ap/middleware/soc/common/hal/yuv_buf_hal.c:L28–L58,L67–L83,L121–L135`、`bk_avdk_smp/ap/middleware/soc/common/hal/include/yuv_buf_hal.h:L33–L43`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/yuv_buf_ll.h:L50–L60,L95–L102,L315–L320`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:L67–L75,L99–L103`。 |
| F | `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L230–L320,L325–L352,L1307–L1358,L1364–L1425,L1431–L1472`、`bk_avdk_smp/ap/middleware/driver/general_dma/dma_driver.c:L338–L352,L643–L658`、`bk_avdk_smp/ap/middleware/soc/common/hal/dma_hal.c:L24–L35`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/dma_ll.h:L26–L27,L365–L374`。 |
| G | `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1683–L1689`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:L1414–L1425,L1429–L1537,L1541–L1741,L1779–L1785`、`bk_avdk_smp/ap/components/bk_peripheral/src/dvp/dvp_sensor_devices.c:L49–L59`。SDK 先开接收，随后写 sensor 模式，未检查后三个返回值。P2 应在 sensor 处于已验证的模式且首个 DMA 目标有效时，才允许写用户帧或发布首帧。 |

### 帧缓冲与容量（D4）

| 路径 | SDK 机制 | P2 容量约束 |
| --- | --- | --- |
| 纯 `IMAGE_YUV` | 每帧申请 `W × H × 2`，写 EM/EMR 基地址，由 YUV_BUF 完成整帧写入。HAL 默认指向 PSRAM，方案分配器使用 PSRAM YUV 池，payload 对齐 32 B。寄存器保存 32 位地址，代码无 SRAM 通路验证。证据 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1276–L1304,L752–L785`、`bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L231–L237`、`bk_avdk_smp/ap/middleware/soc/common/hal/yuv_buf_hal.c:L73–L83`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:L99–L103`、`bk_solution_ai/components/video_engine/video_frame_que.c:L321–L354`、`bk_avdk_smp/ap/components/multimedia/comm/frame_buffer.c:L39–L58`。 | 首版使用 DMA 可见的 PSRAM。SRAM、缓存与非缓存别名的可达范围 **[待原理图/实板确认]**。此路径用寄存器切整帧目的地址，没有通用 DMA 描述符链。 |
| JPEG/H264 | 编码 FIFO 固定 DMA8，32-bit 总线宽度，目的地址自增、环回、repeat；每次传输块 `FRAME_BUFFER_CACHE=10,240 B`。板级编码帧分配项均为 102,400 B。编码 EOF 读 DMA 剩余量计算帧长度，切帧时重设目标。证据 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L237–L320,L790–L902,L953–L1098`、`bk_avdk_smp/ap/components/bk_dvp/include/dvp_private.h:L4–L7`、`bk_solution_ai/projects/beken_genie/ap/config/bk7258_ap/config:L468–L469`、`bk_avdk_smp/ap/components/multimedia/comm/frame_buffer.c:L87–L100`。控制器的行缓冲另以普通 `os_malloc` 申请，H264 为 `W × 32 × 2`，MJPEG 为 `W × 16 × 2`，见 `bk_avdk_smp/ap/components/bk_camera/src/dvp/bk_camera_dvp_ctlr.c:L118–L137`。 | 只作厂商对照。块长度与整帧容量各自校验。32-bit 总线宽度配置需检查源/目的地址和传输粒度。帧超过缓冲可用值时应丢弃并恢复，不能发布环回覆盖过的结果。 |
| 编码与原始帧同时采集 | SM0/SM1 交替，拷贝 DMA 单次模式，JPEG 每块 `W × 8 × 2`，H264 每块 `W × 16 × 2`。行块回调检查目标偏移与 DMA busy，错误时停止拷贝。证据 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L325–L352,L614–L689,L1333–L1358,L1400–L1425,L1461–L1465`、`bk_avdk_smp/ap/components/bk_camera/src/dvp/bk_camera_dvp_ctlr.c:L118–L136`。 | 确认每半缓冲、当前帧和总偏移的界限。容量检查采用 `len <= capacity - offset`，先校验 `offset <= capacity`，处理非整块帧尾和错误状态。 |

D4 输入守卫建议放在配置、入队和写寄存器之前。校验格式、正宽高及 YUV422 偶数宽，按 `W/8`、`H/8` 编程的尺寸必须为 8 的倍数且各自商可放入 8-bit 字段；用受检乘法求行步长与整帧大小。检查地址非空、总线可达、整数加法不回绕、payload 对齐与 `capacity >= stride × H`。若引入通用 DMA 分段，单段长度范围 **1–65,536 B**，因为 LL 写入 `(len - 1) & 0xffff`，SDK 上层只检查最大值。640×480 YUYV 若用无填充字节的通用 DMA 分段，至少 10 段；逐段验证描述符数组容量、偏移、段长、硬件字段和终止条件。前后台使用的描述符也应独占 Cache Line 并按 DMA 访问方向维护一致性。证据 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L1217–L1222,L1289–L1302`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:L67–L75`、`bk_avdk_smp/ap/middleware/driver/general_dma/dma_driver.c:L643–L658`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/dma_ll.h:L365–L374`。

### EOF、错误及关停（D3）

1. **正常续帧。** 顶层 `yuv_buf_isr()` 读状态快照并回写清除。YUV 模式遇到 VSYNC 下降沿会切换一次使能位，然后调用 VSYNC handler；`YUV_ARV` 分支调用 `dvp_camera_yuv_eof_handler()`，其仅在 `MASTER_TURN_ON` 时更新帧号与时间戳、找替换缓冲、把旧帧交工作队列，再编程当前 EM/EMR 地址。拿不到替换缓冲就保留旧目标并放弃交付这一帧。VSYNC 中重开与 EOF 换址在实际 PCB 上的相位 **[待原理图/实板确认]**。证据 `bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L321–L346`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/yuv_buf_ll.h:L235–L244`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L56–L84,L692–L788,L1436–L1440`。
2. **错误检测。** `YUV_BUF_R_INT_STATUS` 在基址加 `0x28`。bit0 VSYNC 下降沿、bit1 YUV 到帧、bit2/3 SM0/SM1 完成、bit4 FIFO full、bit6 传感器分辨率错误、bit7 H264 error、bit8 encoder slow。SDK 在错误回调置 `handle->error`，下一 VSYNC 清错误状态与 sequence，停模块、软复位并重新启动相应模式；编码路径还重启 DMA。原始帧的 EOF 在 `error` 为真时只打印，仍可能请求以成功状态交付。移植时先从同一状态快照判错误，再决定是否发布，合并同帧的多个事件并保证只回调一次。状态布局无单独的帧超时位，可在任务上下文用帧期限监测无 EOF，结合实测同步与行数判别缺帧。证据 `bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/yuv_buf_reg.h:L21–L30`、`bk_avdk_smp/ap/middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:L120–L134`、`bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L321–L392`、`bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L539–L611,L712–L719,L747–L770`。
3. **厂商关闭。** `bk_dvp_close()` 将状态改为 `MASTER_TURNING_OFF`，等 VSYNC 停三种模式并发信号量，等待参数为 500，超时仍 deinit。底层停止/复位 YUV_BUF、关门控与组中断、清事件回调，编码路径停止并释放 DMA，再同步工作线程、释放队列未处理帧和在手帧。中断状态显式回写见 ISR；关闭分支主要依赖软复位与屏蔽。等待线程退出的消息通过非阻塞队列写入，发送结果未检查，移植应另设可靠唤醒和同步。证据 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L371–L459,L461–L533,L698–L709,L1705–L1725`、`bk_avdk_smp/ap/middleware/driver/yuv_buf/yuv_buf_driver.c:L63–L82,L321–L327`、`bk_solution_ai/components/video_engine/video_engine.c:L329–L355`、`bk_avdk_smp/ap/components/bk_camera/src/bk_camera.c:L18–L29`、`bk_avdk_smp/ap/components/bk_camera/src/dvp/bk_camera_dvp_ctlr.c:L31–L59`。
4. **P2 关停契约。** 分开记录流状态（OFF / RUNNING / STOPPING）和目标状态（IDLE / ARMED / WRITING），每次启动递增代次。只有同代、流运行、目标已准备且容量有效时，才允许 EOF 回调或设置下一帧。无下一缓冲时停止写入并保持队列可恢复。停流先关闭重装与发布、屏蔽来源、阻断接收和 DMA 请求，等待写入引擎确定停止，清外设状态和 NVIC pending，再隔离已进入的 ISR 与延期工作。地址寄存器及应用缓冲在确认无在途访问后才能清除或归还。停止超时时做有界复位并验证空闲，仍不确定则隔离这块缓冲。复用同一地址反复启停、晚到 IRQ、停时无 VSYNC 和无空闲缓冲均要测，测试对照见第 5 章。依据厂商状态门禁与 NuttX 重入路径 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L692–L745,L1705–L1725`、`nuttx/drivers/video/v4l2_cap.c:L1983–L2095,L2778–L2820`。

## 4. openVela / NuttX V4L2 接口映射

以下函数签名和行号来自第 1 章标明的公开 NuttX 快照。课程工作树的对应版本 **[待离线树核对]**。

### 最小回调

表中格式数组和帧间隔均取自协商值，间隔为分子/分母（秒）；`int` 回调成功返回 0，失败返回负 errno，指针及布尔回调见对应行。第一个参数始终为各自的设备对象。证据 `nuttx/include/nuttx/video/imgsensor.h:L129–L156,L359–L388`、`nuttx/include/nuttx/video/imgdata.h:L53–L68,L74–L124`。

| 层 | 回调 | 触发、参数和结果 |
| --- | --- | --- |
| sensor | `is_available(sensor)` | 注册时筛选。按板级时序探测，真 ID 匹配返回 true，I²C 失败或不匹配返回 false。探测失败须回滚资源。`nuttx/include/nuttx/video/imgsensor.h:L131–L132,L361`、`nuttx/drivers/video/v4l2_cap.c:L2098–L2117,L3825–L3834`。 |
| sensor | `init(sensor)` / `uninit(sensor)` | 首次 open、最后一次 close。建立或释放供电、XCLK 与 I²C 访问，处理多次调用与部分初始化。 `nuttx/include/nuttx/video/imgsensor.h:L362–L363`、`nuttx/drivers/video/v4l2_cap.c:L3600–L3638,L3642–L3668`。 |
| sensor | `get_driver_name(sensor)` | QUERYCAP、输入枚举，返回常驻名称字符串，用于标识 GC2145。`nuttx/include/nuttx/video/imgsensor.h:L364`、`nuttx/drivers/video/v4l2_cap.c:L2122–L2148,L2161–L2178`。 |
| sensor | `validate_frame_setting(sensor, type, n, fmts, interval)` | TRY/S_FMT 等协商，验流类型、格式数、模式和帧周期；成功 0，否则负 errno。P2 起步只公布已验 VIDEO 的一种格式及离散尺寸。`nuttx/include/nuttx/video/imgsensor.h:L365–L369,L398–L404`、`nuttx/drivers/video/v4l2_cap.c:L1317–L1334`。 |
| sensor | `start_capture(sensor, type, n, fmts, interval)` / `stop_capture(sensor, type)` | 开流下发或确认配置，控制 sensor 发流。因为完成回调路径也可请求 stop，阻塞 I²C 不能在持自旋锁或 ISR 时运行。快停先在接收端隔离写入，sensor 慢操作放可睡眠上下文。`nuttx/include/nuttx/video/imgsensor.h:L370–L376`、`nuttx/drivers/video/v4l2_cap.c:L826–L845,L2003,L2050–L2072`。 |
| data | `init(data)` / `uninit(data)` | 首次 open、最后 close。初始化/释放 SoC 接收器、IRQ、DMA 资源，失败返回负 errno。`nuttx/include/nuttx/video/imgdata.h:L96–L99`、`nuttx/drivers/video/v4l2_cap.c:L3616–L3624,L3654–L3658`。 |
| data | `validate_frame_setting(data, n, fmts, interval)` | sensor 校验后检查接收端的像素格式、尺寸字段、有效对齐、时钟及可支持的流速。`nuttx/include/nuttx/video/imgdata.h:L106–L109`、`nuttx/drivers/video/v4l2_cap.c:L1317–L1334`。 |
| data | `set_buf(data, n, fmts, addr, size)` | 首帧准备和 EOF 续帧。size 是目标容量，验证后保存/编程地址。错误时保证接收端不写这个目标；填地址的路径也须能在完成回调上下文执行。`nuttx/include/nuttx/video/imgdata.h:L101–L104`、`nuttx/drivers/video/v4l2_cap.c:L826–L829,L2080–L2091,L2326–L2336`。 |
| data | `start_capture(data, n, fmts, interval, cb, arg)` / `stop_capture(data)` | 开启含首帧的接收流程，保存回调与上下文；stop 使当前目标停止被写、清 pending 并阻止晚到完成回调。注意缺下一个缓冲也会触发 stop，后续 QBUF 可重新开始。 `nuttx/include/nuttx/video/imgdata.h:L89–L91,L110–L116`、`nuttx/drivers/video/v4l2_cap.c:L826–L845,L2065–L2091,L2336–L2347`。 |
| 可选 | sensor `get_frame_interval(sensor,type,out)` / 控件三回调；data `alloc(data,align,size)` / `free(data,addr)` | 帧率读取与控件按需暴露，未提供时通过宏返回 `-ENOTTY`。自定义 allocator 及 free 成对实现，成功返回对齐 DMA 可达地址，失败 NULL；如果普通系统堆无法保证 PSRAM 区域及对齐，MMAP 需要此对。 `nuttx/include/nuttx/video/imgsensor.h:L147–L156,L377–L388`、`nuttx/drivers/video/v4l2_cap.c:L2644–L2683,L2229–L2258`、`nuttx/include/nuttx/video/imgdata.h:L118–L124`。 |

参考配对为 Spresense **ISX012 + CXD56 CISIF**。sensor 注册其 ops，CISIF 注册数据端 ops，板级 bring-up 调用两端初始化。CISIF 按输入格式选择数据通路并在 `set_buf` 验地址与长度，stop 关闭输入与中断。可借鉴接口分工和寄存器停机顺序，BK7258 的状态、地址约束及寄存器从本报告第 1、3 章推导。证据 `nuttx/drivers/video/isx012.c:L649–L662,L3265–L3282`、`nuttx/arch/arm/src/cxd56xx/cxd56_cisif.c:L263–L270,L959–L1045,L1128–L1132`、`nuttx/boards/arm/cxd56xx/spresense/src/cxd56_bringup.c:L390–L405`。

### 缓冲所有权

上层 ioctl 在 `nuttx/drivers/video/v4l2_core.c:L187–L231` 分派给采集 ops。

```text
应用持有空闲缓冲（USERPTR 或已映射 MMAP）
    │ VIDIOC_QBUF ── 交由 V4L2 队列
    ▼
待采集队列 ── STREAMON + 取 vacant ──► set_buf / start_capture
    ▲                                      │
    │                                      ▼
    │                             data 端独占目标、硬件写帧
    │                                      │ EOF + 写入已完结 + Cache 处理
    │                                      ▼
    │                             complete_capture(result, size, ts, arg)
    │                                      ├── 有下一个 vacant → set_buf → 续帧
    │                                      └── 缺缓冲 → stop_capture → 保持 STREAMON
    │                                      │
    │                                      ▼
    └─ 下游释放引用后再 QBUF ◄─ 应用持有 ◄─ DQBUF ◄─ 完成队列
        STREAMOFF → 阻止后续写入，依停止路径重新建立队列
```

- 公开快照的回调确切名为 `complete_capture`。回调以 0 表示成功，非 0 设 `V4L2_BUF_FLAG_ERROR`，写入 `bytesused`、时间戳，推进队列并唤醒 DQBUF。DQBUF 无帧时非阻塞返回 `-EAGAIN`，成功后回收的是内核容器，应用才可读帧；预览端最后一个引用释放后才能 QBUF。证据 `nuttx/drivers/video/v4l2_cap.c:L1983–L2095,L2295–L2364,L2373–L2444,L2734–L2775`。
- 推荐使用 FIFO 验证逐帧所有权和无空闲缓冲恢复。RING 允许队列回绕与移除最旧未取帧。该快照的 STREAMOFF 改状态并调用 lower-half stop，函数内没有遍历清空所有排队容器；重配、关闭或并发阻塞 DQBUF 的具体取消语义，以离线树为准。证据 `nuttx/drivers/video/v4l2_cap.c:L2447–L2483,L2778–L2820,L1255–L1273`、`nuttx/drivers/video/video_framebuff.c:L188–L200,L205–L248`。
- 此快照的 `is_bufsize_sufficient()` 固定返回 true，首帧和续帧的 `set_buf` 返回值也未消费，包裹的 start/stop 是 void。lower-half 的容量/可达性检查要故障封闭，发现坏目标时保持硬件不写；若课程离线树行为相同，后续实现还须让 QBUF 或 STREAMON 可见地拒绝错误，并验证 MMAP index 与乘法边界。ISR 通知前先发布 DMA 可见状态与 Cache 处理结果，不持有会被 set_buf/stop_capture 再取的驱动锁。证据 `nuttx/drivers/video/v4l2_cap.c:L800–L845,L891–L896,L2080–L2095,L2226–L2257,L2315–L2336`。

### Armv8-M D-Cache 与推荐落盘

- API 为 `void up_invalidate_dcache(uintptr_t start, uintptr_t end)`，头文件 `<nuttx/cache.h>`，末端为开区间。启用 `CONFIG_ARMV8M_DCACHE` 的实现读 Cache Line 大小，完整行 invalidate，非整行端点 clean+invalidate。公开 NuttX 的 `up_get_dcache_linesize()` 来自 CCSIDR 并取可能的 L2 行长上限。BK7258 厂商 ArmStar CMSIS 定义数据 Cache Line **32 B**，NuttX 公开栈的 MMAP 分配也请求 32 B。目标配置启动时核对 API 的实测值及 PSRAM MPU 属性 **[待原理图/实板确认]**。证据 `nuttx/include/nuttx/cache.h:L243–L259,L326–L345`、`nuttx/arch/arm/src/armv8-m/arm_cache.c:L123–L148,L429–L440,L644–L714`、`bk_avdk_smp/ap/components/cmsis/CMSIS_5/CMSIS/Core/Include/core_star.h:L3307–L3308`、`bk_avdk_smp/ap/middleware/arch/cm33/cache.c:L16`、`nuttx/drivers/video/v4l2_cap.c:L2229–L2253`。
- 让每个可缓存 DMA 目标的首地址和分配跨度都按实际 Cache Line 对齐，元数据另放。交给硬件前处理 CPU 遗留脏行，DMA 写完并确认无后续写入后再次 invalidate，再发布帧。USERPTR 要验证独占整条 Cache Line 或采用独立 DMA 缓冲。避免把 DMA 刚写过的数据与其他对象放进同一 Cache Line，防止端点的 clean 写回旧数据；确认 Cache 维护与跨核所有权的同步点。证据 `nuttx/arch/arm/src/armv8-m/arm_cache.c:L664–L714`、`bk_avdk_smp/ap/components/multimedia/comm/frame_buffer.c:L39–L58`。
- **推荐未来路径。** `vendor/beken/chips/bk7258/bk7258_i2c.c` 提供相机的 I²C lower-half/GPIO 模拟适配，`vendor/beken/chips/bk7258/bk7258_dvp.c` 持有 BK7258 接收器、DMA、IRQ 和 imgdata。通用 GC2145 放 `nuttx/drivers/video/gc2145.c`，板级注册放 `vendor/beken/boards/bk7258/convoai-r1/src/bk7258_camera.c`，板号为建议命名。板级负责 pinmux、时钟电源顺序和向 NuttX 注册 `/dev/video0`。可用 `capture_register(devpath, data, sensors, sensor_num)` 直接配对，或按参考板模式先注册两端再 `capture_initialize(devpath)`。证据 `vendor_beken/chips/bk7236n/CMakeLists.txt:L127–L131`、`vendor_beken/boards/bk7236n/bk7236n-evb/src/CMakeLists.txt:L30–L33`、`vendor/template/REMEDE.md:L1–L3,L19–L21`、`nuttx/drivers/video/v4l2_cap.c:L3788–L3855,L3863–L3883`。
- **Kconfig。** 核心用 `CONFIG_I2C`、`CONFIG_DRIVERS_VIDEO`、`CONFIG_VIDEO_STREAM`；GPIO 模拟方案可启用 `CONFIG_I2C_BITBANG`，通过 `i2c_bitbang_initialize()` 接入板级 GPIO 时序（`nuttx/include/nuttx/i2c/i2c_bitbang.h:L68–L83`）。建议新增 `CONFIG_VIDEO_GC2145`（选择 I2C，依赖 VIDEO_STREAM）、`CONFIG_BK7258_DVP`（依赖芯片选择、VIDEO_STREAM、板级 IRQ/时钟能力）及板级开关（依赖前两者）；通用 GDMA 依赖随实际路径启用。Cache 是否启用由 P0 的 Armv8-M Cache 配置与 MPU 决定，驱动按实况走一致性路径。证据 `nuttx/drivers/i2c/Kconfig:L14–L20,L76–L90`、`nuttx/drivers/video/Kconfig:L41–L63,L199–L204`、`nuttx/drivers/video/Make.defs:L31–L42`、`nuttx/arch/arm/src/armv8-m/Kconfig:L12–L29`。新符号是建议，具体芯片 Kconfig 名称 **[待离线树核对]**。

## 5. 人工复核与队友交接

### 8 个优先抽查位置

在 Ubuntu 上先检查路径、提交和本地差异。远端恢复后，这组命令也用于消除本报告的 **[待离线树核对]** 标记。以下命令只读。

```sh
sdk="$HOME/armino/bk_avdk_smp"
ai="$HOME/armino/bk_solution_ai"
vb="$HOME/armino/vendor_beken"
vela="$HOME/vela-opensource"
for p in "$sdk" "$ai" "$vb" "$vela/nuttx" "$vela/apps" "$vela/vendor/template"; do
  test -d "$p" || { printf '缺失 %s\n' "$p"; continue; }
  realpath "$p"
  git -C "$p" rev-parse --show-toplevel HEAD
  git -C "$p" tag --points-at HEAD
  GIT_OPTIONAL_LOCKS=0 git -C "$p" status --short
done
```

| 序号 | 在同一个 shell 运行 | 抽查目标 |
| --- | --- | --- |
| 1 | `grep -n -e DVP_CAMERA -e DVP_CTRL_POWER -e SIM_I2C -e QSPI_LINE_MODE -e LCD_SPI_REFRESH -e VIDEO_ENGINE_ "$ai/projects/beken_genie/ap/config/bk7258_ap/config"` | ID 2、POWER、模拟总线取脚、LCD 单线与 H264 默认。 |
| 2 | `sed -n '44,72p' "$ai/projects/beken_genie/ap/config/bk7258_ap/usr_gpio_cfg.h"` | 核对 GPIO27–39 的 DVP 映射、GPIO28 的启动复用及 GPIO49。 |
| 3 | `sed -n '59,122p' "$sdk/ap/middleware/driver/qspi/qspi_driver.c"` | 对照 `bk_avdk_smp/ap/middleware/soc/bk7258_ap/hal/qspi_ll.h:L29–L41`、`bk_solution_ai/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:L33–L44`，核对单线实际映射和二/四线会覆盖哪些脚。 |
| 4 | `sed -n '17,38p;1395,1426p;1436,1538p;1764,1798p' "$sdk/ap/components/bk_peripheral/src/dvp/dvp_gc2145.c"` | 从 7-bit 地址到两字节 ID、I²C 返回值处理、尺寸分支与支持位。 |
| 5 | `sed -n '614,788p;1475,1531p;1623,1689p;1705,1725p' "$sdk/ap/components/bk_dvp/src/bk_dvp.c"` | 续帧地址、错误和停流状态、传感器设置相对硬件启动的次序。 |
| 6 | `sed -n '231,237p;321,392p' "$sdk/ap/middleware/driver/yuv_buf/yuv_buf_driver.c"` | IRQ 快照与清除次序、VSYNC/EOF 分支、写外存地址；另按第 1 章定位 ICU 表。 |
| 7 | `grep -nF -e 'complete_capture(' -e 'is_bufsize_sufficient(' -e IMGDATA_SET_BUF -e 'capture_streamoff(' "$vela/nuttx/drivers/video/v4l2_cap.c"` | 找离线快照回调的真实命名、容量检查、逐帧重装和停流语义。 |
| 8 | `grep -nF -e 'up_get_dcache_linesize(' -e 'up_invalidate_dcache(' -e NVIC_DCCIMVAC -e NVIC_DCIMVAC "$vela/nuttx/arch/arm/src/armv8-m/arm_cache.c"` | 定位真实 Cache API 和未对齐端点；对照 `nuttx/include/nuttx/cache.h:L326–L345`。 |

### 发给姜博然（P1 LCD）

- 请回传两屏逐信号的 pinmux，注明 QSPI 单线映射和关闭时的解除顺序。重点查 GPIO27 对 QSPI0_IO3、GPIO25 背光对 QSPI0_IO1、GPIO5/6/7 对 QSPI1_IO1/2/3、GPIO45 对 DVP 调试宏。说明 TE 实际接线和 60 MHz SCK 的量测条件。定位见第 1 章核查表。
- 请回传显示 DMA 的实际通道与 cache clean 位置。确认 T4 取最后一笔刷屏传输实际完成，记录双屏分别完成还是取两屏中较晚时间。标出显示异步处理会持有多久的预览缓冲，DMA 完成前应用不得重新 QBUF。现有显示任务的完成回调在等待旧帧后触发，证据 `bk_avdk_smp/ap/components/bk_display/src/spi/bk_display_spi_ctlr.c:L63–L89`、`bk_avdk_smp/ap/middleware/driver/lcd/lcd_spi_driver.c:L518–L533`。

### 发给杜金泽（P0 启动与预览集成）

- 请核对目标 AP 的安全域、AP 核 IRQ 路由、NVIC 与 NuttX IRQ 宏口径、CIS AUXS 的时钟门控和 PSRAM 初始化。确认基线使用 YUV_BUF IRQ58；若启用厂商编码，核对 DMA8 对应 DMA1 CH0 以及目标域 IRQ56/57。明确 I²C ID 2 为 GPIO 模拟，商定与板级 GPIO、I²S1 的初始化顺序。证据见第 1 章时钟和 GPIO 表。
- 商定 `/dev/video0` 首版为 640×480 YUYV、20 fps、紧密行布局。如改用 480×480，请按新的实测帧率、步长与带宽重新协商。初测建议 FIFO 加两个或三个有效 PSRAM 缓冲，每个 VGA 帧 614,400 B；明确 MMAP 或 USERPTR、缓存属性、总预算、DQBUF 后何时可重新归队，以及 RGB565 屏幕缓冲是否独立。容量来源见第 2、3 章。
- 统一单调时基与单位。**T1** 建议取已确认硬件完成该帧写入时的 EOF 时间戳，保留同一个 sequence，把 Cache invalidate 完成后才发布的时间另记，勿用工作线程出队时刻代替。**T2** 为 DQBUF 成功返回，**T3** 为裁缩/转换完成，**T4** 为 SPI 实际传输完成。记录丢帧、PSRAM 配置、缓冲数量、单/双屏和 `T1→T4`。课程分工口径见 `BK7258/BK7258_openVela_团队分工方案.md:L29–L39`，厂商原始 EOF 的打点位置见 `bk_avdk_smp/ap/components/bk_dvp/src/bk_dvp.c:L752–L770`，NuttX 透传时间戳见 `nuttx/drivers/video/v4l2_cap.c:L2030–L2036`。

### 真机验收矩阵

| 缺陷 | 用例与通过条件 |
| --- | --- |
| D1 | 单开相机、单开每块 LCD、两屏加相机。采集 pinmux、XCLK/PCLK/SCL/SCK 波形和 IRQ 计数；不得因开启调试宏、切换线数或关屏而改掉相机脚及门控。 |
| D2 | 先记录实板两次读事务与 ID；拔掉传感器或模拟 NACK 校验不会识别为 GC2145。色条确定 YUYV，记录实测行宽、有效行、帧率；拒绝未实现模式和容量不足的请求。 |
| D3 | 持续 DQBUF/QBUF，耗尽空闲缓冲再补 QBUF，多轮 STREAMON/OFF；在 EOF 邻近停止、断开同步后停止、随后重开。比较状态、序号与 IRQ 计数；停止完成后旧缓冲内容和尾部哨兵保持稳定。 |
| D4 | 使用恰好足够、少一字节、地址未对齐、不可达内存和最大分段边界；用哨兵与整帧校验验证越界和陈旧 Cache。缓存开启、单双屏负载都应稳定，丢弃不完整或超容量帧。 |

本报告记录源码追踪与待测事项。真机测试、虚拟机工作树核对及远端落盘状态见第 1 章。
