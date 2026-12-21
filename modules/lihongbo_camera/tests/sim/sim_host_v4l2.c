// AI-assisted: P2 最小 V4L2 采集，待人工校验
/* Test-only Linux host frame source. Keep sim_camera.c and V4L2 intact. */
#include <errno.h>
#include <linux/videodev2.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sim_hostvideo.h"

struct host_video_dev_s
{
  uint32_t bytes;
  uint32_t format;
  unsigned int serial;
  int64_t due;
  const char *fault;
};

static struct host_video_dev_s camera;

static int64_t now_ms(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

bool host_video_is_available(const char *path)
{
  return true;
}

struct host_video_dev_s *host_video_init(const char *path)
{
  camera.fault = getenv("BK_FAULT");
  if (!camera.fault)
    {
      camera.fault = "";
    }

  return &camera;
}

int host_video_uninit(struct host_video_dev_s *dev)
{
  return 0;
}

int host_video_try_fmt(struct host_video_dev_s *dev, uint16_t w, uint16_t h,
                       uint32_t fmt, uint32_t den, uint32_t num)
{
  return ((w == 640 && h == 480) || (w == 320 && h == 240)) &&
         (fmt == V4L2_PIX_FMT_YUYV || fmt == V4L2_PIX_FMT_UYVY ||
          fmt == V4L2_PIX_FMT_RGB565) ?
         0 : -EINVAL;
}

int host_video_set_fmt(struct host_video_dev_s *dev, uint16_t w, uint16_t h,
                       uint32_t fmt, uint32_t den, uint32_t num)
{
  dev->format = fmt;
  dev->bytes = w * h * 2;
  return host_video_try_fmt(dev, w, h, fmt, den, num);
}

int host_video_start_capture(struct host_video_dev_s *dev)
{
  dev->due = now_ms() + 50;
  return 0;
}

int host_video_stop_capture(struct host_video_dev_s *dev)
{
  dev->due = 0;
  return 0;
}

int host_video_dqbuf(struct host_video_dev_s *dev, uint8_t *addr,
                     uint32_t size)
{
  int64_t now = now_ms();
  if (!dev->due || now < dev->due || size < dev->bytes)
    {
      return -EAGAIN;
    }

  dev->due = now + 50;
  dev->serial++;
  if (!strcmp(dev->fault, "zero") || !strcmp(dev->fault, "ff"))
    {
      memset(addr, *dev->fault == 'z' ? 0 : 255, dev->bytes);
    }
  else if (dev->format == V4L2_PIX_FMT_UYVY)
    {
      /* Repeat 32 bytes from the 2026-12-15 DevKit dump. Both supported
       * frame sizes are multiples of 32. Odd bytes give Y = 59..75.
       */

      static const uint8_t sample[] =
        {
          0x85, 0x3b, 0x77, 0x3b, 0x8a, 0x45, 0x7a, 0x3c,
          0x8b, 0x42, 0x7c, 0x41, 0x88, 0x46, 0x7e, 0x42,
          0x8a, 0x4a, 0x7d, 0x49, 0x8b, 0x49, 0x7b, 0x4a,
          0x8e, 0x48, 0x7c, 0x48, 0x8f, 0x4a, 0x7a, 0x4b
        };

      for (uint32_t i = 0; i < dev->bytes; i += sizeof(sample))
        {
          memcpy(addr + i, sample, sizeof(sample));
        }
    }
  else
    {
      for (uint32_t i = 0; i < dev->bytes; i++)
        {
          addr[i] = (uint8_t)(i + dev->serial);
        }
    }

  return dev->bytes - (!strcmp(dev->fault, "short") ? 1 : 0);
}
