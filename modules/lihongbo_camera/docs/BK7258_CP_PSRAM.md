# BK7258 DevKit 安全 CP 的 PSRAM 启动核查

仅针对许世浩 [PR #2 的 CPU0 补丁](../../xushihao_kernel_xts/patches/0001-vendor-beken-bk7258-cp-irq-tick-heap.patch)。[接入交接清单](BK7258_CP_PSRAM_HANDOFF.md)给出首次上板步骤。模块在本目录的 [C 文件](../src/vendor/beken/chips/bk7258/bk7258_psram.c) 与 [头文件](../src/vendor/beken/chips/bk7258/bk7258_psram.h) 中，未改 P0 启动、链接脚本、堆或相机补丁。

**上板判据**　先确认 CP 的共享时钟与模拟供电前提，再实际读取器件 ID，最后在 AP 停驻、无 DMA、D-cache 关闭时破坏性验证媒体池。只有分区表、启动日志或主机回放都不能证明这块板的实装型号、实测电压或全温时序裕量。

## 证据范围

按提交下载并查阅 [bk_avdk_smp 398cab28b938e69ba2071a597daf00845dd080b6](https://github.com/bekencorp/bk_avdk_smp/tree/398cab28b938e69ba2071a597daf00845dd080b6) 和 [bk_solution_ai 5e3ad9e818d3a3962eb45db23fd71b61238db5af](https://github.com/bekencorp/bk_solution_ai/tree/5e3ad9e818d3a3962eb45db23fd71b61238db5af/projects/beken_genie)。下文及 C 注释用以下固定路径，行号从 1 开始。

|标记|源码|
|---|---|
|A|cp/components/cmsis/CMSIS_5/CMSIS/Core/Include/core_star.h|
|D|[cp/middleware/driver/psram/psram_driver.c](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/cp/middleware/driver/psram/psram_driver.c#L249-L370)|
|H|[cp/middleware/soc/common/hal/psram_hal.c](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/cp/middleware/soc/common/hal/psram_hal.c#L209-L451)|
|M|cp/middleware/soc/common/hal/include/psram_hal.h|
|B|cp/include/soc/bk7258/reg_base.h|
|K|cp/middleware/soc/bk7258/|
|S、L、Y、P|分别为 K 下的 soc/sys_reg.h、hal/sys_ll.h、[hal/sys_hal.c](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/cp/middleware/soc/bk7258/hal/sys_hal.c#L2434-L2478)、hal/psram_ll_macro_def.h|
|F|cp/middleware/driver/|
|C、G|方案仓 projects/beken_genie/ 下的 [cp/config/bk7258/config](https://github.com/bekencorp/bk_solution_ai/blob/5e3ad9e818d3a3962eb45db23fd71b61238db5af/projects/beken_genie/cp/config/bk7258/config#L796-L803) 和 [partitions/bk7258/ram_regions.csv](https://github.com/bekencorp/bk_solution_ai/blob/5e3ad9e818d3a3962eb45db23fd71b61238db5af/projects/beken_genie/partitions/bk7258/ram_regions.csv#L3-L18)|

## 方案参数与证据强度

|项目|能确认的内容|仍需实测或核对|
|---|---|---|
|容量和料号|G:3–4、12–18 按 16 MiB 排布。D:328–344 的三个候选中只有 APS128XXO_OB9 对应 16 MiB，预期 MR0 初值 0x8d08。|D 对容量不符仅警告。日志没有 actual_id。读到 0x8d09 表示 8 MiB APS6408L，仍能覆盖媒体池，但不能沿用完整 16 MiB 布局。|
|工作模式|APS128 走 MODE7、REG5=0x380，写 MR0/4/8。APS64 走 MODE6、同一 REG5，写 MR0/4。两者 REG4[30:28] 均为 5，按 P:96–102、cp/include/driver/psram_types.h:48–57 对应 512-word wrap。|这里描述控制器配置。SDK 未给出该料号全部 PHY 位的电气定义，不能由名称推定具体封装、线宽或眼图。|
|时钟|H:80–112、431–435 以 320 MHz 源、DIV=1 探测，SDK 称 80 MHz。D:323–324 换 480 MHz 源、DIV=1，SDK 称 120 MHz。实板 [SYS dump](../logs/realboard_probe_20261215.log#L812) 的 +0x24 为 0x05038030，位 5、4 均为 1。|cp/middleware/soc/common/hal/include/sys_hal.h:789–795 描述分频为 F/(1+N)，H 的注释公式又不同。这里只承诺复现位值和枚举，不能将控制器内部时钟等同于管脚实测频率。|
|电压|D:98–105、302–303 请求 PSRAM_OUT_1_95V。H:135–151 实际调用 (1,0)，最终 ANA13 高四位为 0x9。|Y:2464–2473 把 (1,0) 注成 1.80 V，与 H 的命名相反。需厂商确认或测 VDDPSRAM，不得凭注释改成 (1,3)。VDDDIG 是另一条电源。|

[出厂日志第 42 行](../../../records/logs/factory_boot_20261219.log#L42) 的字符串与锁定 D:210–213 的日志级别、文案不同。D:205–247 读取 EasyFlash 的 8 字节 psram_id 记录，检查 magic，必要时创建写回任务（D:184–203）。ret=0 与缓存未读到相符，无法据此认定总线读 ID 失败。第 64–65 行为 CPU1 投票。该日志也无法证明 Bootloader 从未触碰 PSRAM。锁定 AP 的 ap/middleware/driver/psram/psram_driver.c:175–185 两个入口均直接失败，初始化责任在 CP。

## 启动、模拟前提与校准

1. C:9–15、410 选 BK7258、BK7236XX 系列、CMSIS，SOC_SMP 关闭。cp/components/cmsis/CMakeLists.txt:9–24 选 CMSIS_5/Device/Beken/bk7236xx/Source/startup_bk7236.c:398–425、437–438。它在 C 运行时前调 F/sys_ctrl/sys_driver.c:348–350 的 sys_drv_early_init，再进 Y:2793–2881。**P0 没有照搬这个全芯片入口**。
2. Y:2747–2818 根据芯片版本处理 ROSC 和 AON_PMU R41 的 LPO 选择，读芯片 ID，开 ANA5 的 DPLL 等，配置 ANA0/2/3。Y:2820–2877 特别要求整组 ANA8–13 配置前后开关 ANA9[9] SPI_LATCH1V，各硅版本值不同。MP A、I/J 及默认分支以 ANA13=0x727070EE 关闭 PSRAM。外设专用 Y:2434–2437、2464–2473 单字段写没有该锁存动作。移植沿用单字段路径，禁止照抄整字覆盖 P0 电源参数。寄存器镜像读回不能证明模拟输出已经生效。
3. Y:2697–2746 在共享时钟初始化中等待 120 个 sys_hal_delay 单位。第 2706 行用逻辑或比较两个不同源，按原文总会调 sys_hal_cali_dpll(0)。Y:1751–1769、2659–2695、S:2074–2075、2098–2099 的顺序为 ANA0[19] 清、等 120、置位、ANA0[4] 清、等 3400、置位、等 3400。随后还可能改 Flash、CPU 时钟，初始化 TIMER0 和 ANASPI。此流程必须由 P0 在安全的时钟切换环境中保证，不能在从 Flash 执行的相机驱动里重复触发。模块只检查 ANA5[5]，它无法证明锁定。未知时保留 P0，先与厂商启动后的时钟及波形对照。
4. cp/components/bk_init/components_init.c:238–251、97–129 在早期调 pm_init 和 bandgap_init。C:934 开 OTP_V1。检查 OTP_VDDDIG_BANDGAP、设备 ID 和范围后才更新 ANA8 BGCAL，失败的默认分支也可能调节，见 Y:1938–1948、S:2450–2451、2476–2477。F/pwr_clk/pwr_clk.c:637–662、715–758 的独立 PM 路径在 CONFIG_SYS_CPU0 条件下首次投票可先将 VDDDIG 调至代码 0xe（K/hal/sys_types.h:621）。Y:530–570 逐档开锁存、改 ANA9[19:16]、关锁存、延时。C 没有明确设置该条件，直接调用 D 也没有此投票。需 P0 依据实际供电、OTP 和 CPU 档位核定，不能自行调核心电压。
5. 方案 cp/cp_main.c:12–24 调 bk_init。cp/components/bk_init/bk_init.c:256–258 → components_init.c:263–266 → F/common/driver.c:286–302、425–436 → D:249–370。D 先判已完成、调度和中断上下文，再按需加锁。**bk_init.c:386–388 的缓存读取在这次 driver_init 之后**。D:308–314 仅在 magic 有效时采用已有 ID。另有 FreeRTOS 的 cp/components/os_source/freertos_v10/portable/MemMang/heap_4.c:626–632按需投票路径，不能假定每次开机必先读 Flash 再探测。
6. C:798–802 开启 PSRAM、系统内存、写穿、校准和自动探测。D:173–181 的 bk_psram_calibrate 只有 TODO 和成功返回，D:249–370 未调用训练。M:96–108 的校准宏在禁用分支。cp/components/bk_cli/cli_psram.c:457–482 的试扫受拼错的 CNOFIG_PSRAM_CALIBRATE 控制，写 REG5 并破坏 0x60000000 的数据，没有选窗算法。实际路径只有固定 MODE、REG5、MR 和等待。无依据添加采样点、DLL、温补或扫眼魔数。若 120 MHz 不稳，禁止发布池，冷启回退 P0，另用诊断构建留在 H:96–99 的 80 MHz 对比并核对共享校准。

## 从供电到模式寄存器

以下顺序对应无可信缓存的冷启动。F/sys_ctrl/sys_driver.h:36–44 用 RTOS 临界区保护共享字段。移植用 NuttX 短临界区，延时和轮询时开放中断。

|阶段|实际寄存器操作|证据|
|---|---|---|
|电压和 LDO|依次置 ANA13[28]、清 [30:29]、自减 500 次、置 [31]、等 1000 µs。每次模拟写后等 SPI_STATE[13] 清。C:1024 及 K/bk7258.defconfig:236 禁用 REG_B 分支，不能误用 +0x2c bit21。|D:302–306，H:23–26、140–142、422–425，F/sys_ctrl/sys_psram_driver.c:75–81、93–109，Y:2434–2437、2464–2478，L:36–68、7892–7912|
|AHBP|投票 AHBP_PSRAM，已开则返回，否则清 SYS +0x40 bit5。C:928 的 FORCE_ON 可更早投票。disckg(1) 在 BK7258 无操作。|H:427–430，cp/components/bk_pm/pm.c:234–237、538–562，K/hal/sys_types.h:325、404–408，F/sys_ctrl/sys_ps_driver.c:49–54，Y:135–147、204–211、2475–2478|
|探测时钟|先 SEL=0 再 DIV=1，开门控 bit19，自减 3000 次。|H:96–99、432–435、450，F/sys_ctrl/sys_clock_driver.c:20–27、296–312，Y:2449–2457、1017–1039，L:748–765|
|释放控制器|REG2 先置 bit0 释放复位，再置 bit1 bypass。每个候选写 REG4、REG5，REG8 写 4 发器件复位，等 500 次。|H:28–36、221–230、313–322、368–373，P:44–72、84–116|
|命令|读写均先写 REG9 地址。读发 REG8=2，等 bit1 清取 REGb。写再填 REGa，发 REG8=1 等 bit0 清。|H:38–78，P:119–163|
|切速|成功后再等 1000 µs，SEL=1、DIV=1，D 检查容量、保存实际 ID 并置完成标志。|D:314–369，H:92–95、105–112|

**三种候选**　M:33–46、H:362–415。缓存命中分支未检查各初始化函数的返回码。无缓存时按下列次序尝试，BK7258 不走 BK7256 的字节交换。

|器件|控制器配置与期望读值|器件配置|
|---|---|---|
|APS6408L，8 MiB|MODE6 0xd8054041，REG5=0x380，读地址 0 要求 0x8d09|H:209–266，MR0 低 5 位改为 0x13，写回后再读 MR0，读 MR4 并将 [7:5] 改为 6 后写回。|
|APS128XXO_OB9，16 MiB|MODE7 0xd8054049，REG5=0x380，读地址 0 要求 0x8d08|H:310–360，MR0 低 5 位改为 0x1a，MR4 同上，MR8 读改写置 bit6。|
|W955D8MKY-5J，4 MiB|C:14 使 BK7236XX 分支生效，MODE8 0xb0054045，REG5=0x292|H:268–308 复位等待，读 0x01000000，丢弃读值，写 0x1c8f 再读，无比较即成功。无法证明身份，容量也覆盖不了整个池。移植拒绝这个兜底。|

## 防冲突逐寄存器核查

表中“保留”指每次 RMW 只替换所列位，回滚同样按掩码恢复。独占条件包括 AP 停驻，初始化期间无第二个电源管理、QSPI 或模拟写入者。

|安全地址|本模块访问|共享对象与依据|
|---|---|---|
|0xe000ed14|自测只读 CCR[16]|A:517、675–676、2333、2347。D-cache 开启时自测返回 -EBUSY，不写测试区。|
|0x44000104|不写|K/soc/aon_pmu_reg.h:143–155 的 R41[1:0] 为 LPO。common/hal/include/aon_pmu_ll_macro_def.h:686、696–697、766–781 在 cp/middleware/soc/ 下另有 [10:9] PSRAM_IODRV 定义，与该 SoC 的 WAKEUP_ENA/IO_DRV 重叠。H 未调用，禁止套用。|
|0x44010114、0x440100e8|只读 ANA5[5]、SPI_STATE[13]|S:2307、2324，L:36–58。无 DPLL、ROSC 写入。|
|0x44010134|只改 [31:28]|S:2674–2713。保留下方 ALDO/DLDO 和软启动等位，不动 GPIO 电源选择。|
|0x44010040|只清 bit5，失败仅恢复原先关闭的域|S:673、690–697、762–763。保留 CP SysTick bit29 和视频 bit7。QSPI0 也用 AHBP，已开则不做断电操作。|
|0x44010024|只改 bit5、4|S:242–260。保留 DISP[3:0]、QSPI0[10:6] 和 Flash 时钟。|
|0x44010030|只改 bit19|S:344、352、403–410、430。UART0 bit2、QSPI0 bit20、JPEG bit28 不改。|
|0x44010020、0x44010028、0x44010034|不写|S:188–191、233–236、295、321–331、442–472。UART0 时钟、CIS 分频、YUV/H264/CIS 门控不变。|
|0x46080008、0x46080010、0x46080014|复位与 bypass、MODE、REG5|B:76，P:44–72、84–116。专用 PSRAM 控制器，未访问 QSPI0 0x46040000、UART0 0x44820000（B:117、78）。|
|0x46080020、0x46080024、0x46080028、0x4608002c|命令、地址、写数据、只读返回|P:119–163。无 GPIO 或 DMA 写入，不重放旧命令。|
|0x44000400+4×pin，0x440100c0 至 0x440100d8|全部不写|B:69，K/soc/gpio_reg.h:31–35、gpio_map.h:34–39、50–67、70–71、77，S:2021–2054。覆盖 UART0 10/11，LCD0 6/7/22/23/24/25，相机 27–39/42/43/49 及备用 26。|
|0x4481001c、0x44810020、0x44810024|移植不访问|原厂 C:859、cp/components/bk_system/delay.c:23–30、F/timer/timer_driver.c:635–640、K/hal/timer_hal.c:24–31、68–84 用 TIMER0，可能开通道、锁存计数并轮询。移植改用 up_udelay，需核准 P0 LOOPSPERMSEC，保留 SysTick。|

**LCD0 的限定**　方案 ap/config/bk7258_ap/config:603、1253、1509、1793–1794 选择 GC9D01、单线 QSPI。方案仓 components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c:21、33–38 用 25 背光、7 DC、6 RESET。SDK ap/middleware/driver/qspi/qspi_driver.c:59–73 仅映射 22/23/24。K/hal/qspi_ll.h:29–41 的四线配置会占 25/26/27，其中 27 与相机 MCLK 冲突。不要在联调时切成四线。

## 地址属性、失败处理与验证边界

- B:19–28、43–47、56、76 和 cp/include/soc/bk7258/soc.h:29–30 给出安全数据区 0x60000000、非安全别名 0x70000000、独立 MPC 0x41100000。C:1028 选 SPE=1。64 MiB 是地址窗口。MPC、SAU/IDAU 和总线主设备访问权限仍需实板确认，不能靠关闭 MPU 绕过。cp/components/bk_cli/cli_psram.c:787–790 的安全分块是测试代码，不代表本板当前配置。
- C:416–417、655、659 及 K/mpu_cfg.c:90–96、111–116、122–125 把 0x60000000–0x63ffffff 设为 Normal、非共享、非缓存（属性 1，0x44），与 QSPI0 窗口分离。CONFIG_PSRAM_WRITE_THROUGH 仅提供区域接口（D:163–171，H:172–202，P:171–181），初始化没有设置覆盖通道。PR #2 补丁行 772–821 关闭 I/D-cache 和 MPU。若将来开启缓存，要先提供非缓存映射或在 CPU/DMA 交接时做完整的缓存维护。DSB 单独不能冲刷缓存。
- 模块冷启动独占，已就绪直接返回，重入或发现已开的门控/LDO 返回 -EBUSY。DPLL 未使能为 -EAGAIN。错误 ID 为 -ENODEV。H:48–75 的五次读尝试、十次轮询和 5000 次间隔被保留并明确为有界循环。超时后重新释放控制器并重放该型号，防止丢失已写 MR。未识别时才换型号。写超时直接终止。模拟写和发命令都有限次等待，耗尽为 -ETIMEDOUT。时钟、模拟读回或内存不符为 -EIO。
- 失败保持控制器复位，尽力恢复 MODE、REG5、bypass、时钟、AHBP 和 LDO 字段。若模拟 SPI 卡住则不向忙的接口追加写入，电源状态未知，断电冷启。超时保护不能解除硬件总线挂死或捕获 SecureFault/BusFault。掉电后软件 ready 失效，需冷启动。自测失败不改变硬件初始化标志，板级必须独立阻止发布媒体池。
- [主机回放](../tests/psram/run.sh) 覆盖两条 APS 命令序列、未知 ID、读写卡死、模拟忙、模式不响应、共享位、重复调用、范围溢出和故障注入。自测限 G:15，首地址与长度均 32 B 对齐，先全区按 32 位写地址，再整区读并逆序复读各块尾首，第二遍取反。不会恢复原数据。主机通过不代表实板时序、DMA 一致性或 16 MiB 全容量通过。
