/* // AI-assisted: 主机测试最小 imgsensor.h 桩，已人工校验 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <sys/videoio.h>

#define IMGSENSOR_PIX_FMT_UYVY 0
#define IMGSENSOR_PIX_FMT_YUYV 1

typedef enum imgsensor_stream_type_e
{
  IMGSENSOR_STREAM_TYPE_VIDEO = 0,
  IMGSENSOR_STREAM_TYPE_STILL = 1
} imgsensor_stream_type_t;

typedef struct imgsensor_format_s
{
  uint16_t width;
  uint16_t height;
  uint32_t pixelformat;
} imgsensor_format_t;

typedef struct imgsensor_interval_s
{
  uint32_t numerator;
  uint32_t denominator;
} imgsensor_interval_t;

struct imgsensor_s;
struct imgsensor_ops_s
{
  bool (*is_available)(struct imgsensor_s *sensor);
  int (*init)(struct imgsensor_s *sensor);
  int (*uninit)(struct imgsensor_s *sensor);
  const char *(*get_driver_name)(struct imgsensor_s *sensor);
  int (*validate_frame_setting)(struct imgsensor_s *sensor,
                                imgsensor_stream_type_t type,
                                uint8_t nr_datafmt,
                                imgsensor_format_t *datafmts,
                                imgsensor_interval_t *interval);
  int (*start_capture)(struct imgsensor_s *sensor,
                       imgsensor_stream_type_t type,
                       uint8_t nr_datafmt,
                       imgsensor_format_t *datafmts,
                       imgsensor_interval_t *interval);
  int (*stop_capture)(struct imgsensor_s *sensor,
                      imgsensor_stream_type_t type);
  int (*get_frame_interval)(struct imgsensor_s *sensor,
                            imgsensor_stream_type_t type,
                            imgsensor_interval_t *interval);
};

struct imgsensor_s
{
  const struct imgsensor_ops_s *ops;
  size_t fmtdescs_num;
  const struct v4l2_fmtdesc *fmtdescs;
  size_t frmsizes_num;
  const struct v4l2_frmsizeenum *frmsizes;
  size_t frmintervals_num;
  const struct v4l2_frmivalenum *frmintervals;
};
