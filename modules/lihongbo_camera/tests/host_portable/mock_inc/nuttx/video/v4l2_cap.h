/* // AI-assisted: 主机测试最小 v4l2_cap.h 桩，已人工校验 */
#pragma once
#include <stddef.h>
#include <nuttx/video/imgdata.h>
#include <nuttx/video/imgsensor.h>

int capture_register(const char *devpath, struct imgdata_s *data,
                     struct imgsensor_s **sensors, size_t sensor_num);
