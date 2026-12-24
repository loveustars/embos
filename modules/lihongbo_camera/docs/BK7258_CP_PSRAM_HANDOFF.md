# BK7258 CP PSRAM 接入交接清单

许世浩（P0 前提与代码审查）、杜金泽（统一分支与联调协调）确认以下配置与集成方式；**因全组仅有一块开发板且当前在李宏博手中，后续全部实板烧录与真机验收统一由李宏博执行并回传原始串口日志**。当前交付为独立源码和主机测试，P0 固件尚未接入。[寄存器、校准依据与风险](BK7258_CP_PSRAM.md)

## 1. 初始化入口　□ board_late_initialize（建议）　□ beken_start.c

许世浩确认 CPU0 安全态、AP 停驻、共享 DPLL 已校准、VDDDIG 与模拟锁存前提、VDDPSRAM 实测档位、up_udelay 的 1 ms 误差和 MPC 权限。条件未满足时沿用 SRAM 启动。禁止直接调用厂商全芯片 early_init 覆盖正在运行的 Flash、CPU 和 32 kHz 时钟。

- 将本模块 src/vendor/beken/chips/bk7258/ 下的 bk7258_psram.c、.h 同步到目标 chips/bk7258/。PR #2 的 nsh 配置写作 ../vendor_beken，P2 的 p2-cam 写作 ../vendor/beken，按实际 CONFIG_ARCH_CHIP_CUSTOM_DIR 与 CONFIG_ARCH_BOARD_CUSTOM_DIR 对齐，只留一份。
- 在芯片 CMakeLists.txt 的 SRCS 列表和 Make.defs 的 CHIP_CSRCS 同时加 bk7258_psram.c。建议用默认关闭的 BK7258_PSRAM 布尔选项控制编译和调用，依赖 ARCH_CHIP_BK7258、非 SMP。板级目标需能包含芯片目录。保持 PR #2 的 CONFIG_BOARD_LATE_INITIALIZE=y。
- 在 boards/bk7258/bk7258-devkit/src/beken_ap.c 的现有 board_late_initialize 内合并下段，置于相机注册和任何媒体分配前。文件顶部包含 bk7258_psram.h 和 syslog.h。首测固件关闭相机和 LCD DMA，确保池未被占用。若以后必须早期加堆，改在 beken_start.c 完成 .data/.bss、串口和时钟准备后、nx_start 前初始化，并重新验证临界区和延时可用性。

```c
/* One-time destructive qualification build only. */
int psret = bk7258_psram_init();
syslog(LOG_NOTICE, "PSRAM init=%d ready=%d\n",
       psret, (int)bk7258_psram_is_ready());
if (psret == 0)
  {
    psret = bk7258_psram_selftest(0x60190000u, 0x200000u);
    syslog(LOG_NOTICE, "PSRAM 2MiB=%d\n", psret);
  }
if (psret == 0)
  {
    psret = bk7258_psram_selftest(0x60390000u, 0x58000u);
    syslog(LOG_NOTICE, "PSRAM slot tail=%d\n", psret);
  }
if (psret < 0)
  {
    syslog(LOG_ERR, "PSRAM unavailable (%d)\n", psret);
    return;
  }
```

## 2. 内存归属　□ 独立媒体池（建议）　□ 分离的多区域堆

杜金泽确认独占区间和 DMA 完成条件。许世浩在链接图和分配器中排除重叠。

- 保留 [0x60190000, 0x60700000)，共 0x570000 字节。单帧 614400 B，三帧 1843200 B。当前 bk7258_camera_plat.c:84–94 固定四槽，合计 0x258000 B，末端为 0x603e8000。以上自测只覆盖四槽，扩大用途前先测余下区域。
- 如需 CONFIG_MM_REGIONS > 1，仅把另行核准的非重叠区通过 up_addregion / kumm_addregion 等对应堆接口注册一次。厂商 CP 堆参考区为 [0x60700000, 0x60720000)，需单独验证。不可同时交给系统堆和媒体池，不能把待自测区提前分配。
- init 成功仅代表控制器已配置。自测、归属、缓存和总线写入排空均确认后，才可调用 bk7258_camera_psram_set_ready(drained) 并检查返回值。drained 必须能证明 YUV 写入已停止，不能用恒真函数替代。生产镜像移除破坏性测试，禁止对在用的池重复运行。

## 3. 真机验收　□ 李宏博实板烧录并留存原始串口日志　□ 许世浩/杜金泽复核日志与合入

先在 embos 根目录执行 `modules/lihongbo_camera/tests/psram/run.sh`。按[封装和回退说明](../../../records/06_BK7258_烧录与回退操作说明.md)准备 CP 镜像。冷启，用 UART0 115200 8N1 记录启动到 NSH。首测读启动日志，PR #2 没有 psram_test 命令。确保 LOG_NOTICE 可见，核对 init=0、ready=1、2MiB=0、slot tail=0。调试器在 probe 比较 MR0 时记录原始读值，切速后核对 0x44010024 & 0x30 为 0x30、0x44010040 bit29 保持 1。每次断电重试，保留失败样本。

```sh
uname -a
ps
free
uptime
sleep 1
uptime
dmesg
```

比对 [P0 基线](../../xushihao_kernel_xts/logs/board_boot_nsh.log#L17-L28)，串口无乱码，时间约前进一秒。独立池方案下 free 不应多出媒体池容量。若命令或启动日志缺失，先检查配置和日志后端。出现超时、Fault 或校验错误时禁用相机，断电回退 P0，保留错误码及寄存器快照。

仅在集成 P1/P2 应用和真实 drained 回调后再执行下列命令，确认单线屏色序、单帧和 60 帧连续采集、结束后堆与时基正常。

```sh
ls /dev
lcd_demo rgb
bk_camtest single -f uyvy
bk_camtest stream -q -f uyvy -r 20 -c 60
free
uptime
```
