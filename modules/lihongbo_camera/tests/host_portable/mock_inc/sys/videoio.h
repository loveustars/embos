/* // AI-assisted: 主机测试最小 sys/videoio.h 桩，已人工校验 */
#pragma once
#include <stdint.h>

#define v4l2_fourcc(a, b, c, d) \
  ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define V4L2_PIX_FMT_UYVY v4l2_fourcc('U', 'Y', 'V', 'Y')
#define V4L2_PIX_FMT_YUYV v4l2_fourcc('Y', 'U', 'Y', 'V')

enum v4l2_buf_type
{
  V4L2_BUF_TYPE_VIDEO_CAPTURE = 1
};

enum v4l2_frmsizetypes
{
  V4L2_FRMSIZE_TYPE_DISCRETE = 1
};

enum v4l2_frmivaltypes
{
  V4L2_FRMIVAL_TYPE_DISCRETE = 1
};

struct v4l2_fract
{
  uint32_t numerator;
  uint32_t denominator;
};

struct v4l2_fmtdesc
{
  uint32_t index;
  uint32_t type;
  uint32_t flags;
  char description[32];
  uint32_t pixelformat;
};

struct v4l2_frmsize_discrete
{
  uint32_t width;
  uint32_t height;
};

struct v4l2_frmsizeenum
{
  uint32_t index;
  uint32_t pixel_format;
  uint32_t type;
  struct v4l2_frmsize_discrete discrete;
};

struct v4l2_frmivalenum
{
  uint32_t index;
  uint32_t pixel_format;
  uint32_t width;
  uint32_t height;
  uint32_t type;
  struct v4l2_fract discrete;
};
