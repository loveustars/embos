<!-- // AI-assisted: BK7258 相机接入与真机验收交接，CP 接线待上板验证 -->
# P2 · GC2145 → BK7258 YUV_BUF → NuttX V4L2

当前目标是 PR #2 的 CP/CPU0 安全态。相机独占外设，AP 停用。源文件在 `modules/lihongbo_camera/src`。本次完成主机回归和 ARM 目标文件检查，整机链接及 D1–D4 真机验收仍待进行。

## 2026-12-15 出厂固件实测与源码核对

依据 [原始串口日志](../logs/realboard_probe_20261215.log) 的 `media dvp open yuv 640X480`，仅针对 beken_genie。出厂固件运行值用于对照，P2 自编固件仍需上板验证。以下 SDK 路径相对 `bk_avdk_smp/ap`，除另注外均为 `398cab28`。

- **分频。** `middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:53` 和 `yuv_buf_reg.h:23–28` 给出 CTRL[11:10]，掩码 3、移位 10。[hal_yuv_buf_types.h:37–42](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/ap/include/driver/hal/hal_yuv_buf_types.h#L37-L42) 将编码 0、1、2、3 分别定义为 DIV_4、DIV_6、DIV_2、DIV_3。`components/bk_dvp/src/bk_dvp.c:1217,1267–1284` 初配 DIV_3，经 `middleware/driver/yuv_buf/yuv_buf_driver.c:120–128`、`middleware/soc/common/hal/yuv_buf_hal.c:28–35,73–81`、`hal/yuv_buf_ll.h:45–47` 写入。原实现沿用初值，多置 bit 11。实板 (0x00080601 >> 10) & 3 = 1，故采用 DIV_6。置位 bit 19、10、9、0 得到 0x00080601，清 ENABLE 后为 0x00080600。GPIO27 的 24 MHz 单独走 CIS AUXS，见 `dvp_common.c:28–69`。
- **出厂固件溯源限制。** 日志 1207–1219 中 yuv_mode 打印行号 1627，指定 SDK 为 1278。`yuv_buf_driver.c:222–226` 另提供运行时改分频接口，在指定 SDK 的 AP 源码及方案仓 C 文件中未查到调用点。厂商另一版本 [release/v3.0.1 的 bk_dvp.c:1586–1589](https://github.com/bekencorp/bk_avdk_smp/blob/release/v3.0.1/ap/components/bk_dvp/src/bk_dvp.c#L1586-L1589) 在注册 ISR 后再设时钟，[video_common_driver.c:115–121](https://github.com/bekencorp/bk_avdk_smp/blob/release/v3.0.1/ap/components/bk_dvp/src/video_common_driver.c#L115-L121) 对 24 MHz 写 DIV_6。这条路径能解释差值，但没有出厂固件对应提交或寄存器写跟踪，不能认定它就是本板最后写入者。
- **复位与门控。** `yuv_buf_struct.h:28–39`、`yuv_buf_ll.h:28–42`、`yuv_buf_driver.c:59–60` 表明 GLOBAL bit 0 为低有效 soft_reset，先清再置，bit 1 为 clk_gate_bypass，随后显式置 1。原先只保留 bit 1，初始为 0 时会丢失旁路。实板 GLOBAL=3。DEV_STATUS +0x0C 在采集中连续三次为 0x00000000，不能用零值判断空闲，保留 P0 的 idle 和 fence 契约。
- **格式。** `components/bk_peripheral/src/dvp/dvp_gc2145.c:91–96,213–218,1767–1768` 在页 0 写 0x84=0x02 并标 YUYV，另一处 0x0a 在页 2。[GC2145 寄存器定义](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/gc2145.c#L40) 和 [输出格式表](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/gc2145.c#L558-L583) 也将页 0 的 0x02 对应 YUYV。`bk_dvp.c:1226–1242`、`hal_yuv_buf_types.h:24–29`、`yuv_buf_struct.h:46,56`、`yuv_buf_ll.h:150–152` 对应输入选择 CTRL[3:2] 的 0=YUYV、1=UYVY、2=YYUV、3=UVYY。`yuv_buf_hal.c:35,58–62` 设置选择值、关闭 memrev。这些定义未给出纯 YUV 写 PSRAM 时各字节位置的真值表。
- 日志 1344–1376 的两个帧头显示亮度在奇数位。按本板结论对外使用 **UYVY**，即 U0 Y0 V0 Y1。保留页 0 原表和 CTRL[3:2]=0，不在软件里交换字节。**[待真机上板复测]** 中性画面不能独立区分 U/V，也不能定位重排发生在哪一级。需回读实板页 0 的 0x84，用已知红蓝色块对比 DVP 总线与 PSRAM。
- **离线 ABI。** `include/sys/videoio.h:107`、`include/nuttx/video/imgsensor.h:118`、`include/nuttx/video/imgdata.h:42` 已定义 UYVY。`drivers/video/v4l2_cap.c:647–648,686–687` 在 convert_to_imgdatafmt 和 convert_to_imgsensorfmt 中直接映射，两个下层枚举均为 0。`v4l2_cap.c:907–914,1311–1315,2566–2570` 覆盖默认格式、每像素 2 B 和格式校验。无公共 ABI 改动。

### P0 寄存器对照

出厂环境 SOC_ADDR_OFFSET = 0，YUV_BUF 基址 0x48020000，DEV_ID=0x00797576，VERSION=0x00010002。PR #2 的 CP 使用零偏移。SYS_CTRL 基址 0x44010000，以下读数来自日志 818、1388、1500 行附近。共享寄存器只作对照，禁止整字回放。

| 偏移 | 打开前 | 纯 YUV 运行中 | 关闭后 |
| --- | --- | --- | --- |
| +0x28 | 0x0000000C | 0x0027800C | 0x0027800C |
| +0x30 | 0xC70A8095 | 0xDF0A8095 | 0xCF0A8095 |
| +0x34 | 0x00000000 | 0x00000209 | 0x00000000 |
| +0x40 | 0x60000480 | 0x60002500 | 0x60002580 |

## CP 平台核对与上板边界

所有 SDK 路径锁定在 [398cab28](https://github.com/bekencorp/bk_avdk_smp/tree/398cab28b938e69ba2071a597daf00845dd080b6)。以下 CP 寄存器文件均位于 `cp/middleware/soc/bk7258`。出厂固件运行在双核环境，表中列出的是整个系统的快照。

| 地址 | 相机写掩码 | 依据和边界 |
| --- | --- | --- |
| +0x28 | 0x003f8000 | `soc/sys_reg.h:295,327–331`。选择 3、分频 19。关闭时仅撤门控，保留分频。 |
| +0x30 | 0x10000000 | `soc/sys_reg.h:344,427–431`。bit 28 为共享 JPEG 时钟。AP 的 `middleware/driver/sys_ctrl/sys_video_driver.c:62–86,299–355` 中，H264、YUV 都投票给它。bit 27 为 PHY。 |
| +0x34 | 0x00000209 | `soc/sys_reg.h:442–453,471–472`。bit 9 属于 CIS，bit 0 和 3 属于 H264 和 YUV。保护预先使能的共享时钟，YUV 已被占用时拒绝接管。 |
| +0x40 | 0x00000080 | `soc/sys_struct.h:350–356`。VIDP 低有效。bit 8、13 为 BTSP、OFDM 电源控制。保留 PR #2 SysTick 的 bit 29。 |

从原始初值只开启相机，+0x30 与 +0x40 得到 `0xd70a8095` 和 `0x60000400`。实测额外差异为 `0x08000000` 和 `0x2100`，关流后依然存在。测试先检查每次写掩码，再在寄存器桩中独立叠加这三位，逐字比较运行及关闭快照。没有证据确定当时写入这些位的模块。CPU 调频和多所有者投票须由系统电源管理统一仲裁，当前只支持独占 CP，不模拟 SDK 的 480 MHz 投票。

- **GPIO**　`soc/gpio_map.h:55,57–67`、`../common/hal/gpio_hal.c:208–223` 对应 GPIO27 复用槽 1，GPIO29–39 槽 0。`hal/gpio_ll.h:122–153,192–195,245–261` 确认低有效输出使能及输入位。原始日志 1285–1303 行显示 XCLK 和 DVP 低字节为 0x48。GPIO42/43 的原厂快照低字节 0x03，不能照搬它驱动软件 I²C。释放的控制位为 0x3c，拉低为 0x04，位 0 由线路决定。GPIO 输入及开漏释放接口返回 int，以报告非法引脚。临界区只保护本核，须避免其他驱动同时接管或在运行中修改相同门控。GPIO52 供电归板级管理。
- **时序**　`ap/components/bk_dvp/src/bk_dvp.c:1487–1517` 仅明确 RESET 拉高后等 10 ms。额外的 RESET 低和 XCLK 稳定各 10 ms 是保守初值。PR #2 的 `CONFIG_BOARD_LOOPSPERMSEC=20000` 需配合实测波形校准。待上板复核 24 MHz、100 kHz、ACK、上升沿和最小脉宽。
- **D4**　板级先完成 PSRAM 控制器与缓存配置，预留 `[BASE, END)` 并确认 CP 和 YUV 总线访问权限。四个连续 600 KiB 槽位起于 BASE。窗口默认与 DISPLAY slab 重叠，启用显示内存池时须先划分独占子区。未就绪不试读 PSRAM。锁定 NuttX `dd92bcf4` 的 `drivers/video/v4l2_cap.c:2238–2256` 一次申请整批帧。分配器只在 SRAM 保存连续区长度。
- **D3**　`ap/middleware/driver/yuv_buf/yuv_buf_driver.c:49–78` 采用停流、复位、关门控。`ap/middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:38–39` 没有定义能确认写响应完成的状态位。PR #2 未提供总线排空原语。板级确认上述 D4 条件后，必须在打开数据端前调用 `bk7258_camera_psram_set_ready(drained)`，传入在关中断时可用、确认 YUV 所有写响应完成的非阻塞函数。默认无此函数，分配失败且不能挂接 DMA 目标。禁止传恒真函数。CTRL 关闭回读和 DSB 只保证本核控制顺序。前 128 次轮询超时后，立即永久隔离池，保持复位并再轮询 128 次。即使迟到排空也返回 `-ETIMEDOUT`。未排空则关 YUV 门控并 PANIC。待上板用写响应追踪和帧尾哨兵核验，特别是断同步和中途停流。
- **T1/T2**　默认均用 CLOCK_MONOTONIC。平坦构建可启用 `CONFIG_BK7258_CAMERA_CUSTOM_TIME`，应用和 ISR 共用同一函数。PR #2 `beken_timerisr.c` 实际为 32000 Hz，每 tick 320 个计数。PENDST 跨 CURRENT 采样处理单次回绕，输出单位为微秒，分辨率为 31.25 µs。长时间关中断丢失多次 tick 无法重建。待实测 IRQ 延迟、Cache 耗时及时间偏差。临界区声明来自 `include/nuttx/spinlock.h:1531–1542`。

## 文件和合入步骤

| 文件 | 作用 |
| --- | --- |
| `nuttx/drivers/video/gc2145.c`、`nuttx/include/nuttx/video/gc2145.h` | 与 SoC 无关的 I²C 驱动、配置表、能力描述、板级供电回调 |
| `vendor/beken/chips/bk7258/bk7258_camera_plat.{c,h}` | CP 平台实现、逻辑引脚功能、时基 |
| 同目录 `bk7258_i2c_bitbang.c`、`bk7258_dvp.c` | 软件总线、YUV_BUF 数据端和 ISR |
| `vendor/beken/boards/bk7258/bk7258-devkit/src/bk7258_camera.c` | 上电、复用、探测、注册、回滚 |
| `Kconfig.p2_fragment` | 按注释拆分到视频、芯片及板级菜单 |
| `patches/v4l2_cap.patch` | 可选的上层补丁草案，仅在临时副本试用 |
| `tests/host_portable/` | 编译、寄存器表比对、主机回归、补丁诊断和日志。不要加入产品构建 |

1. 按 [模块说明](../README.md) 应用 PR #2 和新版 P2。芯片与板级构建规则、IRQ 74、`board_late_initialize()` 和 `p2-cam` 已包含在 vendor 补丁内。勿重复注册。P1 只取 GC9D01 和 lcdspi 三个核心文件验证叠合，另一套 P0 与重复的 board_late_initialize 不参与。
2. 通用传感器和应用另行复制。仅将 `Kconfig.p2_fragment` 中 `VIDEO_GC2145` 起到 `config BK7258_DVP` 之前的部分加入 `nuttx/drivers/video/Kconfig`。在视频 Make.defs 的 `ifeq ($(CONFIG_VIDEO_GC2145),y)` 内加入 `CSRCS += gc2145.c`，在视频 CMakeLists.txt 对应条件下加入相同源文件。检查应用目录发现与构建开关。
3. 选择 `vendor/beken/boards/bk7258/bk7258-devkit/configs/p2-cam`。先验证只读探测与拒绝路径。具备 D3、D4 条件后再做采集。确认供电与 Cache 一致性，另行验证可选 V4L2 补丁。

### 增量接入与回归

- NSH 推荐 `CONFIG_NSH_MAXARGUMENTS=16`。在隔离 sim:nsh 的 nuttx 目录执行 `kconfig-tweak --set-val NSH_MAXARGUMENTS 16`、`make -j4 olddefconfig`、`make -j4`。最长已测命令含命令名共 16 项。若显式写出全部 9 对参数和 -q，共 21 项，需要提高上限或省略默认参数。
- 真机先运行 `bk_camtest single -f uyvy`，再运行 `bk_camtest stream -q -f uyvy -r 20 -c 60`。应用先 S_FMT，再 S_PARM。GC2145 在 frmintervals 首项声明 1/FPS，默认 1/20。capture_open 先用此值初始化，S_FMT 因而可以通过固定帧率校验。get_frame_interval 对 VIDEO 且非空输出返回 1/FPS，其余返回 -EINVAL。其他编译档位需传相同的 -r 值。
- 注意离线 `capture_g_parm` 只在采集中调用 IMGSENSOR_GET_FRAME_INTERVAL，并直接传 parm->type。V4L2_BUF_TYPE_VIDEO_CAPTURE 为 1，IMGSENSOR_STREAM_TYPE_VIDEO 为 0。因此回调会拒绝该原始枚举，框架随后回退到缓存的协商间隔。该行为不影响 S_PARM。此次保持原上层及补丁逻辑不变，回调的直接调用已单测，实板读回不能证明调用到了正确的 sensor 类型。
- MMAP 的 alloc_buf 接受 0 或不超过 32 的 2 的幂。底层一律向 PSRAM 分配器请求 32 B 对齐。set_buf 和 USERPTR 的实际地址校验保持不变。

## 离线接口、表来源与限制

- 基线为 bk_avdk_smp `398cab28` 和 bk_solution_ai `5e3ad9e8`，均为 `release/v3.1.1.10`。引脚依据 `projects/beken_genie/ap/config/bk7258_ap/{config,usr_gpio_cfg.h}`。SDK `ap/components/bk_peripheral/src/dvp/dvp_gc2145.c:41–882` 的 6 张表原样保留，含 Apache-2.0 版权声明和原有禁用块。初始化有效写入 585 对，VGA 40 对，四档帧率各 17 对。每个构建只接受选定的一个模式，默认 VGA UYVY 1/20。15、25、30 fps 供实测，未实测前不宣称支持。未启用 480×480。
- **色条缺口**。指定提交的 GC2145 文件无已标明的色条开关表，未猜测数值。调试接口 gc2145_colorbar 仅在初始化时使用。取得可审核的成对序列后，在板级 gc2145_bind 之后、注册前填写 bars_on、bars_off 及条目数，确保结尾回到页 0。使能 VIDEO_GC2145_COLORBAR 时缺表返回 -ENOTSUP，原 capture_open 会把 sensor init 失败转换为 -ENODEV。默认关闭，普通采集不依赖该接口。
- `i2c_master.h:135–156` 与 `drivers/i2c/i2c_bitbang.c:110–250,257–289`。传 0x3c，线上为 0x78/0x79。分别读 F0、F1，各自使用 NOSTOP 加重复 START。只接受成功 0 或完整消息数，NACK、短传输或 ID 错误立即回滚。注册探测后掉电，首次 open 重新探测、写表、读回页 0 格式/尺寸/消隐寄存器。消隐读回不能替代实际帧率测量。
- `v4l2_cap.h:70–73`、`v4l2_cap.c:777–821,874–935,3412–3538,3544–3602`。真实顺序为 sensor.init → data.init，开流 SET_BUF → data.start → sensor.start。因此阻塞 I²C 在首次 open 完成。data.init 失败显式补偿 sensor.uninit。停流仅停止接收端，传感器保持供电至最后 close。上层用 V4L2_PIX_FMT_UYVY，两个 lower-half 分别使用 IMGSENSOR_PIX_FMT_UYVY 和 IMGDATA_PIX_FMT_UYVY。该版枚举检查为 index > *_num，单项填最大合法下标 0。
- `imgdata.h` 的回调为 `int (*)(uint8_t, uint32_t, const struct timeval *, void *)`。ISR 读一次状态立即 W1C。错误优先，先停写，下一 VSYNC 软复位后以非零结果和 0 字节归还坏帧。断同步时依赖应用 poll 超时后 STREAMOFF。正常 EOF 确认写完、invalidate 后释放下层临界区再回调。回调可以重入 set_buf 或 stop，代次不变且成功补缓冲才重启写入。纯 YUV 直接写 EM/EMR，不使用通用 DMA 描述符。
- `nuttx/cache.h:243–260,326–346,412–430` 的 up_flush_dcache 与 up_invalidate_dcache 以 uintptr_t 起止地址表示半开区间。入硬件前 flush，结束后 invalidate。超时不发布当前帧，当前会话进入 STOPPING，隔离 MMAP 池，直至复位由平台回收。上层忽略 stop 错误，USERPTR 的安全依赖硬件 fence，应用不能单凭 STREAMOFF 返回值断定硬件已经停止。
- 同 fd 重启会重新检查并编程首目标，不能沿用下层旧指针。原上层 STREAMOFF 保留容器，相同数量 REQBUFS 也可能不重建。**同 fd 可靠测试方法**是 FIFO 下先 DQBUF 取尽所有已提交缓冲，STREAMOFF，重新 QBUF 后 STREAMON。若中途停流仍有上层持有的缓冲，保持其内存有效，不能重复入队或立即释放，优先 close/open 后重建。初版不提供跨线程阻塞 DQBUF 取消或强制清空上层队列。
<!-- // AI-assisted: 离线采集上层拒绝非法入队并处理下层失败，已人工校验 -->

- `patches/v4l2_cap.patch` 在队列接管前拒绝非法 MMAP 下标与 P2 UYVY、YUYV 两种紧密格式的过小或未对齐 USERPTR，拒绝 S_FMT 尺寸窄化，传递首次启动失败，续帧失败停写并通知 POLLERR。恢复时若缓冲已入队，不假装撤回所有权。异步错误通知不保证晚到的 poll 能收到，保留超时及关闭重建。补丁面向本项目单摄像头，未改变通用 STREAMOFF 容器语义。未修改原树。

## 验证命令和边界

[复现命令和日志](../README.md#32-本机回归) 包括 Apple clang 五驱动链接、错误注入、CMake 源列表、三种补丁顺序和 Cortex-M33 目标文件检查。主机模拟 MMIO、W1C、IRQ、Cache 调用、传感器总线和排空响应，不能据此确认硬件停写、真实 ACK 波形或帧率。历史 sim:nsh 记录保留原日期。
