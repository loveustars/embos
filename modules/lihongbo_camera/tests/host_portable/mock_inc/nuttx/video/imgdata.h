/* // AI-assisted: 主机测试最小 imgdata.h 桩，已人工校验 */
#pragma once
#include <stdint.h>
#include <sys/time.h>

#define IMGDATA_PIX_FMT_UYVY 0
#define IMGDATA_PIX_FMT_YUYV 1

typedef struct imgdata_format_s
{
  uint16_t width;
  uint16_t height;
  uint32_t pixelformat;
} imgdata_format_t;

typedef struct imgdata_interval_s
{
  uint32_t numerator;
  uint32_t denominator;
} imgdata_interval_t;

typedef int (*imgdata_capture_t)(uint8_t result, uint32_t size,
                                 const struct timeval *ts, void *arg);

struct imgdata_s;
struct imgdata_ops_s
{
  int (*init)(struct imgdata_s *data);
  int (*uninit)(struct imgdata_s *data);
  int (*set_buf)(struct imgdata_s *data, uint8_t nr_datafmt,
                 imgdata_format_t *datafmts, uint8_t *addr, uint32_t size);
  int (*validate_frame_setting)(struct imgdata_s *data, uint8_t nr_datafmt,
                                imgdata_format_t *datafmts,
                                imgdata_interval_t *interval);
  int (*start_capture)(struct imgdata_s *data, uint8_t nr_datafmt,
                       imgdata_format_t *datafmts,
                       imgdata_interval_t *interval,
                       imgdata_capture_t callback, void *arg);
  int (*stop_capture)(struct imgdata_s *data);
  void *(*alloc)(struct imgdata_s *data, uint32_t align_size, uint32_t size);
  void (*free)(struct imgdata_s *data, void *addr);
};

struct imgdata_s
{
  const struct imgdata_ops_s *ops;
};
