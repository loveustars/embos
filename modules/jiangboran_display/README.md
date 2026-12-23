# 姜博然 GC9D01 单屏显示

分支 `feature/g06-spi-gc9d01-lcd`。本目录包含单屏轮询、可选 DMA、NSH 基准程序和 P0 板级补丁。P0 与 P1 轮询版已整机链接和封装，首次上板见 [轮询固件上板说明](P1轮询固件_上板说明.md)。

## 接线与控制器

项目采用的 `bk_solution_ai` 提交为 `5e3ad9e818d3a3962eb45db23fd71b61238db5af`，`bk_avdk_smp` 提交为 `398cab28b938e69ba2071a597daf00845dd080b6`。Beken Genie 选用 160×160 GC9D01，启用 `CONFIG_LCD_SPI_REFRESH_WITH_QSPI`。第一块屏走 QSPI0 单线 SPI 模式。

| 信号 | SDK 对应的 BK7258 GPIO |
| --- | --- |
| SCK、CS、MOSI | 22、23、24，复用编号 3 |
| D/C、RESET | 7、6，RESET 低有效 |
| 背光 | 25，高有效 |

引脚表来自 [Beken Genie 播放器配置](https://github.com/bekencorp/bk_solution_ai/blob/5e3ad9e818d3a3962eb45db23fd71b61238db5af/components/bk_dual_screen_avi_player/bk_dual_screen_avi_player.c) 和 [BK7258 QSPI 引脚定义](https://github.com/bekencorp/bk_avdk_smp/blob/398cab28b938e69ba2071a597daf00845dd080b6/cp/middleware/soc/bk7258/hal/qspi_ll.h)。GPIO25 复用为背光，GPIO27 在厂商 AP 配置中用作摄像头 MCLK，因此显示驱动只映射 QSPI0 的 SCK、CS 和 IO0。还需用 R1 V1.1 原理图或实板确认这些信号，并与摄像头负责人核对。启动前确认 P0 给目标运行核开放了 QSPI0、GPIO 和系统时钟寄存器，并取得 QSPI0 独占使用权。

## 应用补丁

先在 `vendor/beken` 的 `c5a79f67211b12837985786a8cca0d2ac4d40caf` 基线上应用项目根目录 `patches/` 的两个 P0 补丁，或使用已包含两者的 P0 联调分支。随后从 openVela 根目录执行以下命令。应用仓的锁定基线为 `dcc6a95c3b323e533c98fde8fb209f99e24f0fdd`。

```bash
git -C vendor/beken am /path/to/display/patches/vendor-beken/*.patch
git -C apps am /path/to/display/patches/apps/*.patch
git -C nuttx am /path/to/display/patches/nuttx/*.patch
```

轮询使用 `configs/p1-poll/defconfig`，DMA 使用 `configs/p1-dma/defconfig`。两者都继承 P0 的 `nsh`，可参照 [p1.config](p1.config) 将显示和测量选项移入已联调的 P0 配置。NuttX 补丁用于锁定内核 `dd92bcf425738734d1b8aed09c2bd4dbe3f2e438` 的无网络构建，让 RPMsg 用户套接字头文件只在使用该服务时引入。

P0 的 IRQ、时基、堆和串口是上板前置条件。显示注册在 `boards/bk7258/bk7258-devkit/src/bk7258_lcd_bringup.c`，若 P0 分支已实现 `board_late_initialize()`，把显示注册合入已有入口。

## 刷屏接口和 T4

- `LCDDEVIO_GETVIDEOINFO` 返回 160×160、单平面 `FB_FMT_RGB16_565`。
- `LCDDEVIO_PUTAREA` 的坐标从 0 开始且含结束坐标。全屏坐标为 `0..159`，行步长为 320 字节。区域写入支持带填充的行步长。
- 应用传入普通小端 RGB565。驱动逐行把高字节放在前面并写入 QSPI0。杜金泽接入时，删除 `preview_test.c` 中用于模拟传输的提前字节交换。
- `PUTAREA` 为同步调用。驱动等到 QSPI0 报告命令完成且 TX 不忙才返回成功。预览应用可在返回后立即记录 `CLOCK_MONOTONIC` 为 T4，并归还已结束引用的采集缓冲。若写屏返回错误，应计为失败帧并走缓冲回收路径。
- 同一把互斥锁保护控制命令和整个像素事务。DMA 走 32 字节对齐的暂存区，发送前清理 D-Cache，并等待 DMA0 和 QSPI0 都完成。DMA 仅用于全宽区域。两套配置使用相同的 QSPI0 时钟和像素输入。

## 真机演示与记录

```text
nsh> ls /dev
nsh> lcd_demo rgb
nsh> lcd_demo checker
nsh> lcd_demo motion
nsh> lcd_demo bench
nsh> lcd_demo off
nsh> lcd_demo rgb
```

依次检查红绿蓝顺序，棋盘左上方红标和右下方蓝标，动态标记从左向右移动，以及熄屏后恢复。圆屏外缘遮住的角落不用于判断偏移。`bench` 刷 100 个全屏画面，输出 `PUTAREA` 调用耗时的最小值、平均值、最大值和应用像素缓冲字节数；绘图和演示等待位于计时区间之外。

两种模式分别记录固件提交号、defconfig、实测 SCK、100 帧平均耗时及原始串口日志。CPU 占用用任务 CPU 时间增量除以同一测量窗口的墙钟时间，记录所用的任务统计功能；峰值内存应包含全帧缓冲、任务栈和驱动所需缓冲，记录测量口径。演示中 51,200 字节是帧缓冲大小，峰值内存仍需实测。

| 模式 | 分辨率和格式 | 刷新耗时 | CPU 占用 | 峰值内存 | 状态 |
| --- | --- | --- | --- | --- | --- |
| QSPI0 单线轮询 | 160×160 RGB565 | 未测试 | 未测试 | 未测试 | 待上板 |
| QSPI0 单线 DMA | 160×160 RGB565 | 未测试 | 未测试 | 未测试 | 已实现候选路径，待上板 |

提交合入前，模块负责人应按团队规范逐行复核 AI 辅助代码，记录复核结果，并将实测原始日志保存到本目录 `logs/`。
