// AI-assisted: GC2145 传感器与板级供电接口，已人工校验
#pragma once
#include <nuttx/config.h>
#include <sys/videoio.h>
#include <nuttx/i2c/i2c_master.h>
#include <nuttx/video/imgsensor.h>

/* One fixed mode per build. Select alternatives only after board testing. */

#ifndef CONFIG_VIDEO_GC2145_FPS
#  define CONFIG_VIDEO_GC2145_FPS 20
#endif

struct gc2145_s
{
  struct imgsensor_s sensor;
  struct i2c_master_s *bus;
  int (*power_on)(struct i2c_master_s **bus);
  void (*power_off)(void);
  const uint8_t (*bars_on)[2];
  const uint8_t (*bars_off)[2];
  size_t on_count;
  size_t off_count;
  bool ready;
};

/* Board owns the object for the lifetime of capture_register(). */

int gc2145_bind(struct gc2145_s *dev,
                int (*on)(struct i2c_master_s **), void (*off)(void));
bool gc2145_ready(const struct gc2145_s *dev);
int gc2145_colorbar(struct gc2145_s *dev, bool enable);
