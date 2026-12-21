<!-- // AI-assisted: P2 最小 V4L2 采集，已人工校验 -->
# BK7258 P2 · bk_camtest

课程树只新增 `apps/examples/bk_camtest/` 的五个文件。模拟器、故障注入脚本和日志单独存放，不参与板级构建。测试基线为课程离线源码，参考清单第 4、5 章。本次验证范围见下文，尚未链接实板固件、上板或验证 CMake 构建。

## BK7258 实板用法

GC2145 + YUV_BUF 纯 YUV 路径使用 640×480 **UYVY**。应用默认仍为 YUYV，以保留已有模拟器命令。对本板每条命令显式加 `-f uyvy`。

```sh
bk_camtest single -f uyvy
bk_camtest single -f uyvy -m userptr -r 20
bk_camtest stream -q -f uyvy
bk_camtest stress -f uyvy
```

仅在 P0 确认缓冲来源、停写和保护后运行实板 USERPTR 和负测。见[实板日志](realboard_probe_20261215.log)及[驱动核查依据](../bk7258_p2_camera_staging/README_P2_INTEGRATION.md)。CTRL=0x00080601，PSRAM 按 U0 Y0 V0 Y1 解释。两种 YUV422 均要求偶数宽度，`single` 对 UYVY 取奇数字节 Y，对 YUYV 取偶数字节 Y。RGB565 保留小端 16 位统计。非零比例、全 00、全 FF 均检查全部字节。`stream -q` 只统计采集与时间，不扫描亮度。

合成帧源将实板首帧示例的 32 B 循环填充 UYVY 帧。两种内存方式均应得到 `bytesused=614400`、`Y min=59 max=75 mean=68.812 nonzero=100.000%`。均值按千分位截断。同一字节序列误读偶数位会得到 119、143、130.812。静默流预期只有一行 `ok=60 error_flags=0 timeouts=0` 及计时字段。该样本用于校验取样位置，色度次序仍需用已知颜色复核。

## 复跑

Ubuntu 保留了独立测试目录。以下命令以已经配置好的副本为起点，限制并行度为 4。

```sh
cd <SIM_NUTTX_DIR>
make -j4
bash ../sim/run.sh
# 也可交互运行
./nuttx
```

在 NSH 中运行，子命令写在选项前。

```sh
bk_camtest single
bk_camtest single -d /dev/video0 -w 640 -h 480 -f yuyv -b 2 -m userptr -t 2000
bk_camtest single -f rgb565 -w 320 -h 240 -b 1
bk_camtest stream -c 60
bk_camtest stream -q -c 60
bk_camtest stream -c 3 -q -r 20 -m userptr -b 2 -t 2000
bk_camtest stream -m userptr -c 60
bk_camtest neg
bk_camtest stress
bk_camtest stress -m userptr -b 4
poweroff
```

默认设备为 `/dev/video0`，640×480 YUYV，MMAP、FIFO、2 个缓冲，单帧等待 2000 ms。支持 1 至 4 个缓冲，驱动必须能授予所请求的数量。`-c` 只用于 stream，每次超时占一次尝试，默认 60 次。single 固定 1 帧，stress 固定 10 轮各 5 帧再单独验证恢复，neg 强制单缓冲 USERPTR。发生错误时应用返回非零，批量运行须检查每条命令的结果，不能只看 poweroff 的退出码。

`-r FPS` 取 1 至 120 的正整数，默认 20。设备仍须支持请求的帧率。GC2145 使用单一编译期帧率，若固件选 15、25 或 30，应用要显式指定同一帧率。`stream -q` 可与其他参数混用，正常完成只打印一行统计，仍采集 T1 和 T2，协商失败或设备异常仍报告原因。静默模式下以退出码判断成功，不另打印 PASS 行。

## 帧率协商与 NSH 参数

`capture_open` 在首次打开时用 sensor 的第一项格式、尺寸、帧间隔初始化。未提供时帧间隔回退到 1/15。`capture_s_fmt` 按已有间隔检查新格式，`capture_s_parm` 按当前格式检查新间隔，两者都在停流状态调用。应用顺序为 QUERYCAP → S_FMT → S_PARM → REQBUFS。

[隔离副本临时探测日志](sim/fps-probe.log) 记录了修改应用前的实测。默认 640×480 UYVY、1/15，当时的旧合成帧源不接受 UYVY，直接 S_PARM 得 errno 22。先 S_FMT 选 YUYV 后，1/20 和 1/30 都返回 0，G_PARM 可读回。sim_camera 未实现 get_frame_interval，读回的是上层存储值。合成源仍按 50 ms 目标间隔生成数据，请求 30 不代表实际达到 30 fps。未显式给 -r 时，仅遇 ENOTTY/ENOTSUP 才打印提示并沿用设备默认值。显式给 -r 或收到 EINVAL 等拒绝时均失败。

原配置 NSH_MAXARGUMENTS=7，`apps/nshlib/nsh_parse.c` 在 argc 超限时报警。旧配置下有 4 次警告。隔离配置已改为 16，本轮 42 条用例均与脚本命令匹配，最长一条含命令名在内恰好 16 项，无参数告警。若同时显式写全 9 个带值选项和 -q，共 21 项，可省略使用默认值的参数，或将 NSH_MAXARGUMENTS 调到至少 21。

## 复建配置

使用独立干净的 nuttx、apps 兄弟目录，包含本例。旧的 ARM 编译产物、绝对符号链接及自动生成的 Kconfig 不能混入。以下命令从干净副本的父目录执行，`sim/` 为这里提供的测试目录。复制帧源这一步仅适用于没有摄像头的专用模拟副本。Linux 需具备 Kconfig 工具、主机 GCC、libv4l2 开发库。

```sh
cp sim/sim_host_v4l2.c nuttx/arch/sim/src/sim/posix/sim_host_v4l2.c
cd nuttx
tools/configure.sh -l sim:nsh
kconfig-tweak --enable DRIVERS_VIDEO --enable VIDEO_STREAM --enable VIDEO \
  --enable SIM_CAMERA --enable SIM_CAMERA_V4L2 \
  --set-str SIM_CAMERA_DEV_PATH /dev/video0 \
  --enable EXAMPLES_BK_CAMTEST --set-val VIDEO_REQBUFS_COUNT_MAX 4 \
  --set-val NSH_MAXARGUMENTS 16
make -j4 olddefconfig
make -j4
bash ../sim/run.sh
```

原生 sim 走 Linux V4L2，`CONFIG_HOST_CAMERA_DEV_PATH` 默认为 `/dev/video0`，`CONFIG_SIM_CAMERA_DEV_PATH` 默认为 `/dev/video`。有宿主摄像头时保留原帧源，按实际节点和能力设置路径、格式与尺寸。无摄像头时本测试源以 50 ms 为目标间隔生成 YUYV/RGB565 变化字节或重复的 UYVY 样本，支持 640×480 和 320×240。它不模拟色条、GC2145 时序或 DMA。板上只需集成本例及实际摄像头驱动，开启 DRIVERS_VIDEO、VIDEO_STREAM、EXAMPLES_BK_CAMTEST，不使用模拟帧源。菜单位置为 Application Configuration → Examples。旧工作树若未出现条目，需先重新生成应用 Kconfig。

## 结果与判读

当前脚本共 42 条，新增 UYVY 单帧 MMAP、USERPTR、静默流和奇数宽度拒绝。Ubuntu 隔离副本已用 `make -j4` 重编，逐条比对 42 条命令及预期结果，无参数警告。原始上层缺陷和故障注入仍会产生预期 FAIL。

[基线日志](sim/baseline.log) 使用原版采集上层、FIFO 和 sim_camera，只有 Linux 帧源替换。[-Wall 编译的应用源码](apps/examples/bk_camtest/bk_camtest_main.c) 无编译警告。

| 项目 | 结果 |
| --- | --- |
| D2 单帧 | 两种内存和三种格式通过。VGA 为 614400 B，QVGA 为 153600 B。UYVY 两次均为 Y=59–75、均值 68.812，YUYV 取偶数位，RGB565 统计小端 16 位像素值。非零比例按全部字节计算。 |
| stream | UYVY 静默 MMAP 60/60，17.094 fps。YUYV MMAP 60/60，16.806 fps，静默 MMAP 60/60，17.241 fps，USERPTR 60/60，16.901 fps。四组均为 0 错误标志、0 超时。另测 RGB565 单缓冲 5/5。 |
| D3 stress | MMAP 2 块、USERPTR 4 块和 1 块分别通过 10×5。每组排空 FIFO 后持有全部缓冲 300 ms，逐块复算全帧 FNV-1a，检查 USERPTR 尾部，再归队并验证新帧 EOF。 |
| D2/D4 neg | 非法格式返回 EINVAL。614399 B 和地址偏移 1 B 的 USERPTR 在 QBUF 和 STREAMON 均返回 0，两项判 FAIL，整条 neg 返回失败。 |
| 异常路径 | 5 ms 超时两次、缺失设备、非法参数、无效尺寸、全 00、全 FF 和短帧均被检出。故意注入异常时出现 FAIL 是预期结果。 |

有效 FPS 为成功数除以从 STREAMON 前至末次取帧结束的单调时长。T1 来自 `v4l2_buffer.timestamp` 的 timeval，T2 在 DQBUF 返回后立即读取 CLOCK_MONOTONIC。只汇总有效帧中可比较的时间戳，缺失或倒退时报告失败。真机需保证驱动给出同一时基的 EOF。sim_camera 在宿主取帧后打点，系统 tick 为 10 ms，本轮平均及最大延迟均显示 0.000 ms，不能推断硬件延迟。序号由驱动提供，开头可能重复，耗尽后可重置。

[对照日志](sim/variant.log) 与基线分开。仅在隔离副本运行 `python3 ../sim/check_variant.py`，需在副本根目录有 `.bkcam-disposable` 标记。脚本临时加入针对紧密格式的 QBUF 拒绝逻辑，强制完成回调报错，并在应用已分配区域内翻转哨兵字节。YUYV、UYVY 各三项负测通过、3 个错误标志被计入、哨兵偏移 0 被检出。第二组对照注入 S_PARM 的 ENOTTY 和 EINVAL，验证默认值回退、显式请求失败和拒绝原因记录。脚本最终恢复源文件再构建，恢复后重新确认正常单帧和原始 neg 结果。对照试验使用临时注入逻辑。另在临时副本中应用实际补丁，对两种格式直接测试 is_bufsize_sufficient，等长对齐通过，少 1 B、偏移 1 B、空地址均拒绝。两项试验都不能代替 D4 实板验收。

## 离线接口与真机交接

- `nuttx/include/sys/videoio.h` 定义 V4L2_PIX_FMT_UYVY、V4L2_PIX_FMT_YUYV、V4L2_PIX_FMT_RGB565、V4L2_MEMORY_MMAP、V4L2_MEMORY_USERPTR 和 V4L2_BUF_MODE_FIFO。头文件部分旧注释只提 USERPTR，实际 capture_reqbufs、capture_querybuf 和 capture_mmap 均实现了 MMAP。
- `nuttx/drivers/video/v4l2_cap.c` 提供 QUERYCAP、TRY/G/S_FMT、REQBUFS、QUERYBUF、QBUF、DQBUF、STREAMON/OFF 和 poll。S_FMT 可不回填 stride、sizeimage。应用拒绝非零且不匹配的布局。MMAP 直接返回堆地址，未登记 mm_map，munmap 可返回 EINVAL，最后一次 close 释放堆。STREAMOFF 未清空全部容器，10 轮测试每轮独立打开并关闭；耗尽恢复在同一次开流中完成。
- USERPTR 起址按 32 B 对齐，正常上报容量恰为 W×H×2，末尾 64 B 为 0xA5。负测保留额外物理空间，避免坏驱动直接越过分配边界。应用所见的接受状态不能证明 DMA 已写入。
- 原树 `is_bufsize_sufficient()` 固定返回 true，首帧和续帧的 IMGDATA_SET_BUF 返回值未传到用户态。接板前应在 QBUF 或 STREAMON 可见地拒绝无效目标，底层同时保证不向错误地址写入。未确认 DMA 安全前勿在实板运行 neg。D2 仍需核对 ID、NACK、色条与步长，D3 需验证 EOF 附近停止、断同步停止、停后稳定性和 IRQ，D4 需核对可达性、分段边界、Cache 与双屏负载。
