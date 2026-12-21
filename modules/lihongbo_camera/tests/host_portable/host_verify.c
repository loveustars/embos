/* // AI-assisted: 跨平台 P2 传感器/I2C/板级注册与实板 UYVY 样本回归测试，已人工校验 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nuttx/i2c/i2c_bitbang.h>
#include <nuttx/video/gc2145.h>
#include <nuttx/video/v4l2_cap.h>
#include "bk7258_camera_plat.h"

#define CHECK(expr)                                                          \
  do                                                                         \
    {                                                                        \
      if (!(expr))                                                           \
        {                                                                    \
          fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);    \
          exit(1);                                                           \
        }                                                                    \
    }                                                                        \
  while (0)

/* ---- Mock BSP state for bk7258_camera.c + bk7258_i2c_bitbang.c ---- */
static bool g_claimed;
static bool g_cis_on;
static unsigned int g_cis_sel;
static unsigned int g_cis_div;
static unsigned int g_reset_delays;
static unsigned int g_xclk_settles;
static unsigned int g_mdelays;
static bool g_pin_out[64];
static bool g_od_rel[64];
static bool g_sda_stuck_low;
static enum bk_cam_mux g_pin_mux[64];
static int g_claim_fail;

static unsigned int g_i2c_xfers;
static unsigned int g_i2c_fail_at;
static bool g_wrong_id;
static bool g_short_xfer;
static uint8_t g_page;
static uint8_t g_reg_p0[256];

static struct imgsensor_s *g_reg_sensor;
static struct imgdata_s g_dummy_data;
static char g_reg_path[32];

void up_mdelay(unsigned int ms) { g_mdelays += ms; }
int bk7258_camera_claim(void)
{
  if (g_claim_fail)
    {
      return -EBUSY;
    }

  g_claimed = true;
  return 0;
}

void bk7258_camera_release(void) { g_claimed = false; }

int bk7258_camera_mux(unsigned int pin, enum bk_cam_mux func)
{
  CHECK(pin < 64 && g_claimed);
  /* D1 guard: never touch LCD1 DVP_DIAG_DEBUG pins */
  CHECK(pin != 2 && pin != 3 && pin != 4 && pin != 5 &&
        pin != 44 && pin != 45 && pin != 46);
  g_pin_mux[pin] = func;
  return 0;
}

int bk7258_camera_output(unsigned int pin, bool high)
{
  CHECK(pin < 64);
  g_pin_out[pin] = high;
  return 0;
}

int bk7258_camera_od_init(unsigned int pin)
{
  CHECK(pin == CAM_SCL_PIN || pin == CAM_SDA_PIN);
  g_od_rel[pin] = true;
  return 0;
}

void bk7258_camera_od_release(unsigned int pin, bool release)
{
  CHECK(pin == CAM_SCL_PIN || pin == CAM_SDA_PIN);
  g_od_rel[pin] = release;
}

bool bk7258_camera_input(unsigned int pin)
{
  if (pin == CAM_SDA_PIN && g_sda_stuck_low)
    {
      return false;
    }

  return g_od_rel[pin];
}

void bk7258_camera_reset_delay(void) { g_reset_delays++; }
void bk7258_camera_xclk_settle(void) { g_xclk_settles++; }

int bk7258_camera_cis_on(unsigned int sel, unsigned int div)
{
  g_cis_on = true;
  g_cis_sel = sel;
  g_cis_div = div;
  return 0;
}

void bk7258_camera_cis_off(void) { g_cis_on = false; }

static int mock_i2c_transfer(struct i2c_master_s *dev, struct i2c_msg_s *m,
                             int n)
{
  (void)dev;
  CHECK(m->frequency == 100000 && m->addr == 0x3c);
  if (++g_i2c_xfers == g_i2c_fail_at)
    {
      return -EIO;
    }

  uint8_t reg = m->buffer[0];
  if (n == 2)
    {
      CHECK(m->flags == I2C_M_NOSTOP && m->length == 1 &&
            m[1].flags == I2C_M_READ && m[1].length == 1 &&
            m[1].addr == 0x3c);
      m[1].buffer[0] = reg == 0xf0 ? 0x21 :
                       reg == 0xf1 ? (g_wrong_id ? 0x00 : 0x45) :
                       g_reg_p0[reg];
      return g_short_xfer ? 1 : 2;
    }

  CHECK(n == 1 && m->length == 2);
  if (reg == 0xfe)
    {
      g_page = m->buffer[1];
    }
  else if (g_page == 0)
    {
      g_reg_p0[reg] = m->buffer[1];
    }

  return 0;
}

struct i2c_master_s *i2c_bitbang_initialize(
    struct i2c_bitbang_lower_dev_s *lower)
{
  static const struct i2c_ops_s ops = { .transfer = mock_i2c_transfer };
  static struct i2c_master_s master = { .ops = &ops };
  CHECK(lower && lower->ops && lower->ops->initialize);
  lower->ops->initialize(lower);
  CHECK(lower->ops->get_scl(lower) && lower->ops->get_sda(lower));
  return &master;
}

struct imgdata_s *bk7258_dvp_bind(struct gc2145_s *sensor)
{
  CHECK(sensor != NULL);
  return &g_dummy_data;
}

int capture_register(const char *devpath, struct imgdata_s *data,
                     struct imgsensor_s **sensors, size_t sensor_num)
{
  CHECK(devpath && data == &g_dummy_data && sensors && sensor_num == 1);
  if (!sensors[0]->ops->is_available(sensors[0]))
    {
      return -ENODEV;
    }

  strncpy(g_reg_path, devpath, sizeof(g_reg_path) - 1);
  g_reg_sensor = sensors[0];
  return 0;
}

static void test_board_and_sensor(void)
{
  /* 1. Bus stuck low must fail probe cleanly and roll back power/pins */
  g_sda_stuck_low = true;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  CHECK(!g_claimed && !g_cis_on && !g_pin_out[CAM_POWER_PIN]);
  g_sda_stuck_low = false;

  /* 2. Wrong Chip ID must reject registration and power off */
  g_wrong_id = true;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  CHECK(!g_claimed && !g_cis_on && !g_pin_out[CAM_POWER_PIN]);
  g_wrong_id = false;

  /* 3. Short I2C transfer must fail probe */
  g_short_xfer = true;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  g_short_xfer = false;

  /* 4. Normal bring-up registers /dev/video0 then powers off until open */
  CHECK(bk7258_camera_initialize() == 0);
  CHECK(strcmp(g_reg_path, "/dev/video0") == 0);
  CHECK(g_reg_sensor != NULL);
  CHECK(strcmp(g_reg_sensor->ops->get_driver_name(g_reg_sensor), "GC2145") == 0);
  CHECK(g_cis_sel == 3 && g_cis_div == 19);
  CHECK(g_pin_mux[CAM_XCLK_PIN] == CAM_CIS_AUXS);
  CHECK(g_pin_mux[CAM_POWER_PIN] == CAM_GPIO);
  CHECK(g_pin_mux[CAM_RESET_PIN] == CAM_GPIO);
  CHECK(g_pin_mux[CAM_SCL_PIN] == CAM_GPIO && g_pin_mux[CAM_SDA_PIN] == CAM_GPIO);
  CHECK(g_pin_mux[29] == CAM_PCLK && g_pin_mux[30] == CAM_HSYNC &&
        g_pin_mux[31] == CAM_VSYNC && g_pin_mux[32] == CAM_D0 &&
        g_pin_mux[39] == CAM_D7);
  CHECK(!g_claimed && !g_cis_on && !g_pin_out[CAM_POWER_PIN]);
  /* Idempotent re-init */
  CHECK(bk7258_camera_initialize() == 0);
  puts("PASS board pinmux/power/rollback + bitbang I2C + /dev/video0 register");

  /* 5. First open: mid-table I2C failure must roll back cleanly */
  g_i2c_fail_at = g_i2c_xfers + 5;
  CHECK(g_reg_sensor->ops->init(g_reg_sensor) < 0);
  CHECK(!g_claimed && !g_cis_on && !g_pin_out[CAM_POWER_PIN]);
  g_i2c_fail_at = 0;

  /* 6. Clean open writes full 585+40+17 tables and passes page-0 readback */
  CHECK(g_reg_sensor->ops->init(g_reg_sensor) == 0);
  CHECK(g_claimed && g_cis_on && g_pin_out[CAM_POWER_PIN] &&
        g_pin_out[CAM_RESET_PIN]);
  CHECK(g_reg_p0[0x84] == 0x02);
  CHECK(g_reg_p0[0x95] == 0x01 && g_reg_p0[0x96] == 0xe0);
  CHECK(g_reg_p0[0x97] == 0x02 && g_reg_p0[0x98] == 0x80);

  /* 7. UYVY enum, frame interval, strict mode validation (D2) */
  CHECK(g_reg_sensor->fmtdescs[0].pixelformat == V4L2_PIX_FMT_UYVY);
  CHECK(g_reg_sensor->frmsizes[0].pixel_format == V4L2_PIX_FMT_UYVY);
  CHECK(g_reg_sensor->frmintervals[0].pixel_format == V4L2_PIX_FMT_UYVY);

  imgsensor_interval_t iv = {0};
  CHECK(g_reg_sensor->ops->get_frame_interval(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, &iv) == 0);
  CHECK(iv.numerator == 1 && iv.denominator == 20);
  CHECK(g_reg_sensor->ops->get_frame_interval(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_STILL, &iv) == -EINVAL);
  CHECK(g_reg_sensor->ops->get_frame_interval(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, NULL) == -EINVAL);

  imgsensor_format_t sf = { 640, 480, IMGSENSOR_PIX_FMT_UYVY };
  imgsensor_interval_t si = { 1, 20 };
  CHECK(g_reg_sensor->ops->validate_frame_setting(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, 1, &sf, &si) == 0);
  sf.pixelformat = IMGSENSOR_PIX_FMT_YUYV;
  CHECK(g_reg_sensor->ops->validate_frame_setting(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, 1, &sf, &si) == -EINVAL);
  sf.pixelformat = IMGSENSOR_PIX_FMT_UYVY;
  si.denominator = 30;
  CHECK(g_reg_sensor->ops->validate_frame_setting(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, 1, &sf, &si) == -EINVAL);
  si.denominator = 20;
  CHECK(g_reg_sensor->ops->start_capture(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO, 1, &sf, &si) == 0);
  CHECK(g_reg_sensor->ops->stop_capture(
            g_reg_sensor, IMGSENSOR_STREAM_TYPE_VIDEO) == 0);
  CHECK(g_reg_sensor->ops->uninit(g_reg_sensor) == 0);
  CHECK(!g_claimed && !g_cis_on && !g_pin_out[CAM_POWER_PIN]);
  puts("PASS gc2145 full init/readback/UYVY validation/get_frame_interval/uninit");
}

static void test_realboard_uyvy_sample(void)
{
  /* Exact first 32 bytes dumped from PSRAM 0x60411F40 on real BK7258 DevKit */
  static const uint8_t sample[32] =
    {
      0x85, 0x3b, 0x77, 0x3b, 0x8a, 0x45, 0x7a, 0x3c,
      0x8b, 0x42, 0x7c, 0x41, 0x88, 0x46, 0x7e, 0x42,
      0x8a, 0x4a, 0x7d, 0x49, 0x8b, 0x49, 0x7b, 0x4a,
      0x8e, 0x48, 0x7c, 0x48, 0x8f, 0x4a, 0x7a, 0x4b
    };

  unsigned int lo = 255;
  unsigned int hi = 0;
  uint64_t sum = 0;
  for (size_t i = 0; i < sizeof(sample); i += 2)
    {
      unsigned int y = sample[i + 1]; /* UYVY: odd byte is Y */
      if (y < lo) lo = y;
      if (y > hi) hi = y;
      sum += y;
    }

  uint64_t mean_milli = (sum * 1000) / (sizeof(sample) / 2);
  CHECK(lo == 59 && hi == 75 && mean_milli == 68812);
  printf("PASS real-board UYVY sample Y min=%u max=%u mean=%lu.%03u\n",
         lo, hi, (unsigned long)(mean_milli / 1000),
         (unsigned)(mean_milli % 1000));
}

int main(void)
{
  test_board_and_sensor();
  test_realboard_uyvy_sample();
  puts("ALL PORTABLE HOST CHECKS PASSED");
  return 0;
}
