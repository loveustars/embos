# BK7258 单屏预览

把本目录整体复制到 openVela 的 `apps/examples/bk_preview/`。已提供
Kconfig、Make.defs、Makefile 和 CMakeLists.txt。保留原仓库的
`preview_test/`，两个入口分开构建。只需要转换函数时，复制
`uyvy_to_rgb565.h` 与 `uyvy_to_rgb565.c` 并把后者加入源文件列表即可。

## 主机验证

在本目录运行以下命令，依赖 clang、Python 3 和仓库中的原始串口日志。

```sh
python3 tests/run.py
```

脚本用 `-std=gnu11 -O2 -Wall -Wextra -Werror` 分别构建
`UV_SWAP=0/1`，再给两组加上 ASan、UBSan 和逐帧日志。临时目录保留
可执行文件、输入、原始 RGB565 和 P6 图片，最后一行给出默认顺序的 PPM 路径。
仅运行主机彩条、参数守卫与缓冲故障测试也可直接编译。

```sh
clang -std=gnu11 -O2 -Wall -Wextra -Werror bk_preview_main.c uyvy_to_rgb565.c -o /tmp/bk_preview
/tmp/bk_preview
```

- 彩条在中心 480 列内依次为红、绿、蓝、白、灰、黑，两侧黄色边缘应被完全裁掉。
  纯色精确断言为 `f800 07e0 001f ffff 8410 0000`。红色在内存中为
  `00 f8`。白条每帧下移 16 个输出行，第 8 帧覆盖 128..131 行。
  Python 逐字节核对 PPM 的头和整幅图。
- Python 用逐像素公式核对 25,600 个小端字，包括不同的 Y0/Y1、相邻宏像素
  的独立 U/V 和超出视频标称范围的输入。切换 U/V 时仍用同一份原始输入做比对。
- 从 [2026-12-15 实板日志](../../../../logs/realboard_probe_20261215.log)
  按地址与行偏移提取两段各 64 B 的 PSRAM 内容。每个四字节组原样放入
  两个相邻输出点对应的源宏像素，使 Y0 和 Y1 都经过实际转换函数。
  两段共回放 64 个真实像素，其余位置为固定种子的测试数据。
  `0x60411F40` 的 Y 为 59..87，U/V 为 114..143。
  `0x60669FE0` 的 Y 为 66..86，U/V 为 117..143。
  逐点检查解码亮度与扩展后的 Y 相差不超过 7 级，RGB 最大通道差不超过 55 级。
  近中性样本仅能排查明显偏色，最终 U/V 顺序应结合实拍红蓝色块判定。
- 第 2、4 帧分别返回 `-EIO`、`-ETIMEDOUT`，第 8 帧写屏期间触发 SIGTERM。
  每个槽必须走完 `QUEUED → HELD → WRITING → DONE → QUEUED`。
  期望 `ok=6 failed=2 put_errors=2 returned=8`、`QBUF=8/8 leaked=0`。
  Python 从逐帧记录重算全部四组统计。主机时间只用于验证埋点与计算。

## 采样边界与定点转换

裁剪范围是半开区间 `[80,560) × [0,480)`。每个输出点取对应 3×3 块的左上角。
对源行 `3*dy`，令 `x=80+3*dx`，宏像素在行内的字节基址为
`b=4*floor(x/2)`。U、V 位于 `b+0`、`b+2`，Y 位于 `b+1+2*(x&1)`。
80 为偶数，3 为奇数，故 x 与 dx 同奇偶。

| dx | x | 行内基址 b | U / Y / V 字节偏移 |
|---:|---:|---:|---|
| 0 | 80 | 160 | 160 / 161 / 162 |
| 1 | 83 | 164 | 164 / 167 / 166 |
| 2 | 86 | 172 | 172 / 173 / 174 |
| 158 | 554 | 1108 | 1108 / 1109 / 1110 |
| 159 | 557 | 1112 | 1112 / 1115 / 1114 |

代码每轮处理 `dx=2k` 与 `2k+1`。令 `p=row+160+12*k`，
前者取 `p[0], p[1], p[2]`，后者取 `p[4], p[7], p[6]`（按 U、Y、V 顺序）。
直接把 `row+2*x` 当成宏像素起点会在奇数 x 指向 V，错开两个字节。
两点后源坐标前进 6 像素，即 12 B。最后一行取 y=477。

BT.601 limited-range 采用 32 位 Q8 整数。令 `C=Y-16, D=U-128, E=V-128`。
三个分子依次为 `298C+409E`、`298C-100D-208E`、`298C+516D`。
加 128 后钳位至 `[0,255*256]` 再右移 8 位，最后截取 RGB 高 5/6/5 位。
输入和输出缓冲需分开，转换不分配内存。默认 UYVY，编译时用
`-DUV_SWAP=1` 只交换 U/V 读取位置。BK7258 直接写小端 16 位字，驱动逐行转为线上字节序。

## NuttX 接入与退出

1. 先集成 P1 单线 QSPI0 的 GC9D01 和 P2 GC2145 采集驱动。保持 QSPI0 单线、
   关闭 DVP_DIAG_DEBUG，避免引脚冲突。启用 `CONFIG_VIDEO_STREAM=y`、
   `CONFIG_BK7258_CAMERA_MMAP=y`、`CONFIG_LCD_DEV=y` 和
   `CONFIG_EXAMPLES_BK_PREVIEW=y`。相机支持至少 2 个 FIFO MMAP 缓冲。
2. 在 NSH 执行 `bk_preview 100`，省略参数默认同样为 100 帧。
   单实例独占摄像头。两槽共 1,228,800 B，LCD 暂存缓冲（51,200 B）在运行时从堆分配并在退出时释放，不常驻占用 CP SRAM `.bss`。
   校验单平面 160×160 RGB565，开启显示，刷全屏时起止坐标为 0..159，步长 320 B。
3. T1 取自 DQBUF 返回的 `timestamp`，T2 在 DQBUF 成功时采样，T3 在转换后采样，
   T4 在同步 PUTAREA 返回时采样。开启 `CONFIG_BK7258_CAMERA_CUSTOM_TIME` 时
   T2..T4 同采集端使用 `bk7258_camera_gettime`，默认用 CLOCK_MONOTONIC。
   输出单位为微秒，实际分辨率取决于系统时钟。需要逐帧原始值时打开
   `CONFIG_EXAMPLES_BK_PREVIEW_TRACE=y`，日志在归还后输出。
4. PUTAREA 返回错误时 T4 只标记调用结束。无论刷屏结果如何，先取 T4，再对该槽
   执行 QBUF。短帧和错误帧跳过刷屏，仍归还。仅成功且时间戳有效的帧进入四组
   min/avg/max，均值取整。失败帧计入 failed，真机命令最终返回非零。
5. SIGINT/SIGTERM 处理器只置停止标记。非阻塞 DQBUF 配合 100 ms 轮询，
   约 2 秒无帧则报错退出。已拿到的帧先处理并归还。非法索引或无法恢复的
   QBUF 错误会终止循环，交由 STREAMOFF 和最后一次 close 回收。
   只对已启动的流执行 STREAMOFF，对每个已映射槽执行 munmap，最后关闭两端。
   该版本 capture_mmap 直接返回堆地址，未登记的映射可返回 EINVAL，底层内存在最后一次 close 释放。

在仓库内可选用锁定版本的 openVela 头文件做 Cortex-M33 对象编译检查。
脚本使用 P2 测试配置，覆盖默认时钟及自定义时钟加逐帧日志两种构建。
整机链接、实拍色序、屏幕目视和板上延迟仍需在目标板验证。

```sh
NUTTX=/path/to/openvela/nuttx bash tests/arm.sh
```
