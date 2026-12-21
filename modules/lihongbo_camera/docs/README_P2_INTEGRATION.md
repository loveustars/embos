<!-- // AI-assisted: BK7258 相机接入与真机验收交接，已人工校验 -->
# P2 · GC2145 → BK7258 YUV_BUF → NuttX V4L2

暂存目录为 `modules/lihongbo_camera/src/`。目前是单核 AP、独占摄像头、单消费者、PSRAM 输出 UYVY 的初版。**P0 未实现的接口保留为强符号，缺失时链接失败**。本次检查范围见文末，未链接实板固件，未进行 D1–D4 真机验收。

## 2026-12-15 出厂固件实测与源码核对

依据 [原始串口日志](../P2/realboard_probe_20261215.log) 的 `media dvp open yuv 640X480`，仅针对 beken_genie。出厂固件运行值用于对照，P2 自编固件仍需上板验证。以下 SDK 路径相对 `bk_avdk_smp/ap`，除另注外均为 `398cab28`。

- **分频。** `middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:53` 和 `yuv_buf_reg.h:23–28` 给出 CTRL[11:10]，掩码 3、移位 10。[hal_yuv_buf_types.h:37–42](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/ap/include/driver/hal/hal_yuv_buf_types.h#L37-L42) 将编码 0、1、2、3 分别定义为 DIV_4、DIV_6、DIV_2、DIV_3。`components/bk_dvp/src/bk_dvp.c:1217,1267–1284` 初配 DIV_3，经 `middleware/driver/yuv_buf/yuv_buf_driver.c:120–128`、`middleware/soc/common/hal/yuv_buf_hal.c:28–35,73–81`、`hal/yuv_buf_ll.h:45–47` 写入。原实现沿用初值，多置 bit 11。实板 (0x00080601 >> 10) & 3 = 1，故采用 DIV_6。置位 bit 19、10、9、0 得到 0x00080601，清 ENABLE 后为 0x00080600。GPIO27 的 24 MHz 单独走 CIS AUXS，见 `dvp_common.c:28–69`。
- **出厂固件溯源限制。** 日志 1207–1219 中 yuv_mode 打印行号 1627，指定 SDK 为 1278。`yuv_buf_driver.c:222–226` 另提供运行时改分频接口，在指定 SDK 的 AP 源码及方案仓 C 文件中未查到调用点。厂商另一版本 [release/v3.0.1 的 bk_dvp.c:1586–1589](https://github.com/bekencorp/bk_avdk_smp/blob/release/v3.0.1/ap/components/bk_dvp/src/bk_dvp.c#L1586-L1589) 在注册 ISR 后再设时钟，[video_common_driver.c:115–121](https://github.com/bekencorp/bk_avdk_smp/blob/release/v3.0.1/ap/components/bk_dvp/src/video_common_driver.c#L115-L121) 对 24 MHz 写 DIV_6。这条路径能解释差值，但没有出厂固件对应提交或寄存器写跟踪，不能认定它就是本板最后写入者。
- **复位与门控。** `yuv_buf_struct.h:28–39`、`yuv_buf_ll.h:28–42`、`yuv_buf_driver.c:59–60` 表明 GLOBAL bit 0 为低有效 soft_reset，先清再置，bit 1 为 clk_gate_bypass，随后显式置 1。原先只保留 bit 1，初始为 0 时会丢失旁路。实板 GLOBAL=3。DEV_STATUS +0x0C 在采集中连续三次为 0x00000000，不能用零值判断空闲，保留 P0 的 idle 和 fence 契约。
- **格式。** `components/bk_peripheral/src/dvp/dvp_gc2145.c:91–96,213–218,1767–1768` 在页 0 写 0x84=0x02 并标 YUYV，另一处 0x0a 在页 2。[GC2145 寄存器定义](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/gc2145.c#L40) 和 [输出格式表](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/gc2145.c#L558-L583) 也将页 0 的 0x02 对应 YUYV。`bk_dvp.c:1226–1242`、`hal_yuv_buf_types.h:24–29`、`yuv_buf_struct.h:46,56`、`yuv_buf_ll.h:150–152` 对应输入选择 CTRL[3:2] 的 0=YUYV、1=UYVY、2=YYUV、3=UVYY。`yuv_buf_hal.c:35,58–62` 设置选择值、关闭 memrev。这些定义未给出纯 YUV 写 PSRAM 时各字节位置的真值表。
- 日志 1344–1376 的两个帧头显示亮度在奇数位。按本板结论对外使用 **UYVY**，即 U0 Y0 V0 Y1。保留页 0 原表和 CTRL[3:2]=0，不在软件里交换字节。**[待真机上板复测]** 中性画面不能独立区分 U/V，也不能定位重排发生在哪一级。需回读实板页 0 的 0x84，用已知红蓝色块对比 DVP 总线与 PSRAM。
- **离线 ABI。** `include/sys/videoio.h:107`、`include/nuttx/video/imgsensor.h:118`、`include/nuttx/video/imgdata.h:42` 已定义 UYVY。`drivers/video/v4l2_cap.c:647–648,686–687` 在 convert_to_imgdatafmt 和 convert_to_imgsensorfmt 中直接映射，两个下层枚举均为 0。`v4l2_cap.c:907–914,1311–1315,2566–2570` 覆盖默认格式、每像素 2 B 和格式校验。无公共 ABI 改动。

### P0 寄存器对照

出厂环境 SOC_ADDR_OFFSET = 0，YUV_BUF 基址 0x48020000，DEV_ID=0x00797576，VERSION=0x00010002。P0 需按自身安全域选址。SYS_CTRL 基址 0x44010000，以下读数来自日志 818、1388、1500 行附近。共享寄存器只作对照，禁止整字回放。

| 偏移 | 打开前 | 纯 YUV 运行中 | 关闭后 |
| --- | --- | --- | --- |
| +0x28 | 0x0000000C | 0x0027800C | 0x0027800C |
| +0x30 | 0xC70A8095 | 0xDF0A8095 | 0xCF0A8095 |
| +0x34 | 0x00000000 | 0x00000209 | 0x00000000 |
| +0x40 | 0x60000480 | 0x60002500 | 0x60002580 |

## 文件和合入步骤

| 文件 | 作用 |
| --- | --- |
| `nuttx/drivers/video/gc2145.c`、`nuttx/include/nuttx/video/gc2145.h` | 与 SoC 无关的 I²C 驱动、配置表、能力描述、板级供电回调 |
| `vendor/beken/chips/bk7258/bk7258_camera_plat.h` | P0 必接契约、逻辑引脚功能、时基 |
| 同目录 `bk7258_i2c_bitbang.c`、`bk7258_dvp.c` | 软件总线、YUV_BUF 数据端和 ISR |
| `vendor/beken/boards/bk7258/bk7258-devkit/src/bk7258_camera.c` | 上电、复用、探测、注册、回滚 |
| `Kconfig.p2_fragment` | 按注释拆分到视频、芯片及板级菜单 |
| `patches/v4l2_cap.patch` | 可选的上层补丁草案，仅在临时副本试用 |
| `checks/` | 编译、寄存器表比对、主机回归、补丁诊断和日志。不要加入产品构建 |

1. P0 确定目标目录、核与安全域后，按上述相对路径合入六个生产文件。芯片目录加入芯片与板级私有 include 搜索路径。完成下节的 BSP 实现，确认安全关停后再开放节点。
2. 将 `VIDEO_GC2145` 配置段放入 `nuttx/drivers/video/Kconfig` 的 VIDEO_STREAM 菜单。BK 开关放到 P0 的芯片和板级菜单，加上 P0 最终确定的芯片、板号依赖。启用 I2C、I2C_BITBANG、DRIVERS_VIDEO、VIDEO_STREAM、VIDEO_GC2145、BK7258_DVP、BK7258_CAMERA、BK7258_CAMERA_MMAP、EXAMPLES_BK_CAMTEST。禁用 I2C_BITBANG_NO_DELAY 和 SMP。建议 VIDEO_REQBUFS_COUNT_MAX 至少为 4。使能 D-Cache 时核查 ARCH_DCACHE 和 ARMV8M_DCACHE 同时生效。
3. Make 构建在视频 Make.defs 的 `ifeq ($(CONFIG_VIDEO_GC2145),y)` 内加入 `CSRCS += gc2145.c`。在芯片构建规则按 BK7258_DVP 加入 bk7258_dvp.c，按 BK7258_CAMERA 加入 bk7258_i2c_bitbang.c 和 P0 平台实现，板级规则按 BK7258_CAMERA 加入 bk7258_camera.c。CMake 在相应 library 的 sources 中做相同条件选择。无需链接厂商 SDK。
4. 板级 bring-up 在 GPIO、时钟、PSRAM、Cache 和 IRQ 子系统可用后调用 `bk7258_camera_initialize()`，检查负返回值。使用 `capture_register("/dev/video0", data, sensors, 1)`，不要再注册一套全局 sensor/data。总线为摄像头私有，SDK 的 ID 2 不要求创建公共 /dev/i2c2。该版 i2c_bitbang_initialize 无配对 uninitialize，首次构造后保留唯一 master，每次重新配置引脚。
5. 用 P0 板级 defconfig 重新生成配置、编译及链接，最多 `make -j4`。单独复核可选补丁对其他摄像头的影响。先在无 DMA 风险的条件下做拒绝测试，再分阶段上板。

### 增量接入与回归

- NSH 推荐 `CONFIG_NSH_MAXARGUMENTS=16`。在隔离 sim:nsh 的 nuttx 目录执行 `kconfig-tweak --set-val NSH_MAXARGUMENTS 16`、`make -j4 olddefconfig`、`make -j4`。最长已测命令含命令名共 16 项。若显式写出全部 9 对参数和 -q，共 21 项，需要提高上限或省略默认参数。
- 真机先运行 `bk_camtest single -f uyvy`，再运行 `bk_camtest stream -q -f uyvy -r 20 -c 60`。应用先 S_FMT，再 S_PARM。GC2145 在 frmintervals 首项声明 1/FPS，默认 1/20。capture_open 先用此值初始化，S_FMT 因而可以通过固定帧率校验。get_frame_interval 对 VIDEO 且非空输出返回 1/FPS，其余返回 -EINVAL。其他编译档位需传相同的 -r 值。
- 注意离线 `capture_g_parm` 只在采集中调用 IMGSENSOR_GET_FRAME_INTERVAL，并直接传 parm->type。V4L2_BUF_TYPE_VIDEO_CAPTURE 为 1，IMGSENSOR_STREAM_TYPE_VIDEO 为 0。因此回调会拒绝该原始枚举，框架随后回退到缓存的协商间隔。该行为不影响 S_PARM。此次保持原上层及补丁逻辑不变，回调的直接调用已单测，实板读回不能证明调用到了正确的 sensor 类型。
- MMAP 的 alloc_buf 接受 0 或不超过 32 的 2 的幂。底层一律向 PSRAM 分配器请求 32 B 对齐。set_buf 和 USERPTR 的实际地址校验保持不变。

## TODO(P0) · 杜金泽、许世浩对接清单

| 接口或事项 | 交付与验收条件 |
| --- | --- |
| SOC_ADDR_OFFSET、BK7258_IRQ_YUVB | `reg_base.h:19–28,108` 给出 0x48020000 加偏移，SPE 为 0，另一分支为 0x10000000。实现 soc_offset、irq 或提供确定的宏。按 `icu_map.h:88` 将外部源 58 Group1 映射到实际 NuttX IRQ。核对 AP 中断路由、优先级和 NVIC pending 清除，禁止直接照搬 58 为向量号。 |
| claim/release、mux、output、od_init、od_release、input | 独占并可回滚 GPIO27–39、42、43、49，拒绝与 I²S1、RGB LCD、QSPI 冲突。GPIO49 去 LCD_R1，高电平供电。GPIO28 去 I2S1_MCLK，低→高后 10 ms。GPIO29/30/31 对应 PCLK/HSYNC/VSYNC，32–39 对应 D0–D7。GPIO42/43 去 LCD_G2/B7，开漏释放为高，实测 100 kHz 和上拉。禁用 DVP_DIAG_DEBUG 的 2/3/4/5/44/45/46。QSPI0 四线会抢 27。 |
| reset_delay、xclk_settle、cis_on/off | 实测 RESET 低脉宽、电源斜率和 XCLK 稳定时间。GPIO27 选 CLK_AUXS_CIS，`dvp_common.c:28–69` 的 cksel=3、ckdiv=19，示波器确认 24 MHz。无 PWDN 操作。各 on/claim 函数失败须自行回滚内部半完成状态，release 最终确保掉电、恢复复用。 |
| yuv_on/off | VIDP YUVBUF、电源、YUVBUF/H264 共享时钟门控、CPU 480 MHz 投票、PSRAM 仲裁、IRQ 路由。参考 `yuv_buf_driver.c:49–82,112–120`，关闭时只撤销本模块投票。内部 YUV_MCLK_DIV_6 与 GPIO27 外送时钟分别配置。 |
| yuv_idle、fence、clear_pending | **上板阻断项。** SDK 只有未解释位域的 dev_status，不能推断 busy 位。idle 必须确认引擎空闲及所有 PSRAM 写响应完成，包含所需的总线屏障。ISR 内最多轮询 128 次，超时复位后再轮询 128 次，按实测预算调校。仍忙时 fence 必须切断总线主设备并确认写入排空，做不到就停机，绝不能假成功。清 pending 需使用对应 NVIC 行。 |
| addr_is_dma_valid、psram_alloc/free | 校验完整地址区间、PSRAM 归属、CPU/总线地址一致性、可达性与别名，拒绝 SRAM 和无权限内存。要求独占 32 B 整行、元数据与 payload 隔离，禁止在 REQBUFS 临界区睡眠。单帧 614400 B，2/4 帧为 1200/2400 KiB。USERPTR 的普通 memalign 不保证来自 PSRAM，联调前确认系统堆或改用专用分配器。 |
| bk7258_camera_gettime | 默认 CLOCK_MONOTONIC 转 timeval，核实 ISR 可调用、分辨率及与应用 T2 同源。可用 BK7258_CAMERA_CUSTOM_TIME 接入同一时基的硬件打点。默认 T1 为软件观察到 YUV_ARV 的时间，有 IRQ 响应延迟。dvp_s.eof 与 published 分别保留 EOF 和发布前时刻。 |
| 同步与性能 | 单 NuttX CPU、普通可屏蔽 IRQ、独占 AP 外设。核对 VSYNC 与 YUV_ARV 相位、PCLK 采样沿、异常后关接收是否仍有 VSYNC。SDK 在 VSYNC 处有 MPW2 重启处理，当前不以 VSYNC 伪造 EOF。测量 ISR 整帧 Cache 开销和丢帧，跨核使用须另做同步。 |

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

```sh
cd ~/bk7258_p2_camera_staging
checks/check.sh
checks/check.sh --matrix
python3 checks/tables.py
SIM_NUTTX=<SIM_NUTTX_DIR> checks/host.sh
checks/patch.sh
```

ARM 检查使用课程树 prebuilts 的 GCC 13.4.0，核心参数为 `-std=gnu11 -mcpu=cortex-m33 -mthumb -ffreestanding -nostdinc -fsyntax-only -Wall -Wextra -Werror`。搜索顺序为 checks/mock、暂存传感器头、芯片头、原树 nuttx/include、GCC 内部头。原树 include/arch/chip 指向 R528，所以隔离 config.h、chip.h 和 chip/irq.h，不模拟 V4L2、I²C 或 Cache ABI。不要复制这些 mock 到 BSP。

本次检查见 [checks/results.log](checks/results.log)。四个驱动及更新后的 bk_camtest 应用五个翻译单元严格检查均为 0 错误、0 警告。Kconfig 片段用 kconfig-conf 和最小依赖独立解析，默认 20 fps。主机测试依赖上一阶段已配置的 sim 头文件和 Linux GCC，将普通用户态内存段放到寄存器模型地址，不访问物理硬件。验证 UYVY 枚举和两层校验、拒绝 YUYV、0x84 原值、GLOBAL=3 及 CTRL 开关值 0x00080601/0x00080600，验证 get_frame_interval 的 VIDEO、STILL 和空输出，验证分配对齐 0/4/16/32 通过、3/64 拒绝，同时覆盖探测失败、模式、缓冲拒绝、回调重入、旧代次、超时隔离等逻辑。补丁已通过 `git apply --check` 和 `patch --dry-run -p1`，只在临时副本执行 `patch -p1`。原文件严格检查 14 条诊断，补丁后 10 条，均为既有的未完整初始化、符号比较和未使用形参问题，未新增诊断。另在临时副本启用 CONFIG_BK7258_DVP，直接调用补丁后的 is_bufsize_sufficient。YUYV、UYVY 均接受 32 B 对齐的 614400 B，拒绝 614399 B、偏移 1 B、空指针。尚未进行完整板级构建。

隔离 sim:nsh 的 42 条基线命令符合预期，未触发 NSH 参数警告。UYVY 单帧 MMAP、USERPTR 均为 614400 B，奇数位 Y 最小 59、最大 75、均值 68.812。静默流 60/60，零错误、零超时。原树 neg 仍接受小缓冲和未对齐地址，两个 FAIL 作为已知缺陷保留。故障注入后已恢复源文件并重编。详见 [P2 说明](../P2/README.md)。

真机验收依次进行 D1 双屏共存及引脚波形、D2 ID/NACK 与色条和帧率、D3 同 fd 与重新打开、断同步停流、EOF 附近停止和耗尽恢复、D4 地址边界与 Cache 开关对照。确认下层停写和保护、上层拒绝策略后再运行 `bk_camtest neg -f uyvy`。保留 IRQ、代次、序号、T1/T2、整帧校验和哨兵记录。
