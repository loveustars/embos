// AI-assisted: DevKit 相机供电、复用、探测与 V4L2 注册，已人工校验
#include <nuttx/config.h>
#include <nuttx/arch.h>
#include <nuttx/video/v4l2_cap.h>
#include <errno.h>
#include "bk7258_camera_plat.h"

/* Board bring-up is serialized. Later calls run under capture lock_open_num.
 * No PWDN pin. Never enable DVP_DIAG_DEBUG GPIO2/3/4/5/44/45/46 (LCD1).
 */

static struct gc2145_s sensor;
static bool claimed;
static bool powered;
static bool reset_owned;
static bool clocked;

static void power_off(void)
{
  if (clocked)
    {
      bk7258_camera_cis_off();
      clocked = false;
    }

  if (reset_owned)
    {
      bk7258_camera_output(CAM_RESET_PIN, false);
      reset_owned = false;
    }

  if (powered)
    {
      bk7258_camera_output(CAM_POWER_PIN, false);
      powered = false;
    }

  if (claimed)
    {
      bk7258_camera_release();
      claimed = false;
    }
}

static int power_on(struct i2c_master_s **bus)
{
  /* usr_gpio_cfg.h:49-61,71. GPIO29..39 in ascending order. */
  static const enum bk_cam_mux dvp[] =
    {
      CAM_PCLK, CAM_HSYNC, CAM_VSYNC, CAM_D0, CAM_D1, CAM_D2,
      CAM_D3, CAM_D4, CAM_D5, CAM_D6, CAM_D7
    };

  int ret = bk7258_camera_claim();
  if (ret < 0)
    {
      return ret;
    }

  claimed = true;
  ret = bk7258_camera_mux(CAM_POWER_PIN, CAM_GPIO); /* remove LCD_R1 */
  if (ret == 0)
    {
      powered = true;
      ret = bk7258_camera_output(CAM_POWER_PIN, true);
    }

  if (ret == 0)
    {
      ret = bk7258_camera_mux(CAM_RESET_PIN, CAM_GPIO); /* remove I2S1_MCLK */
    }

  if (ret == 0)
    {
      reset_owned = true;
      ret = bk7258_camera_output(CAM_RESET_PIN, false);
    }

  if (ret == 0)
    {
      bk7258_camera_reset_delay();
      ret = bk7258_camera_output(CAM_RESET_PIN, true);
    }

  if (ret == 0)
    {
      up_mdelay(10); /* bk_dvp.c:1487-1495 */
      for (unsigned int i = 0; i < sizeof(dvp) / sizeof(dvp[0]); i++)
        {
          ret = bk7258_camera_mux(CAM_PCLK_PIN + i, dvp[i]);
          if (ret < 0)
            {
              break;
            }
        }
    }

  if (ret == 0)
    {
      ret = bk7258_camera_mux(CAM_XCLK_PIN, CAM_CIS_AUXS);
    }

  if (ret == 0)
    {
      ret = bk7258_camera_cis_on(3, 19); /* dvp_common.c:28-69, 24 MHz */
    }

  if (ret == 0)
    {
      clocked = true;
      bk7258_camera_xclk_settle();
      ret = bk7258_camera_i2c(bus);
    }

  /* Sensor always calls power_off on failure, including partial setup. */
  return ret;
}

int bk7258_camera_initialize(void)
{
  static bool registered;
  static struct imgsensor_s *sensors[] = { &sensor.sensor };
  if (registered)
    {
      return 0;
    }

  int ret = gc2145_bind(&sensor, power_on, power_off);
  if (ret < 0)
    {
      return ret;
    }

  /* capture_register probes is_available() before creating the node. */
  ret = capture_register("/dev/video0", bk7258_dvp_bind(&sensor), sensors, 1);
  registered = ret == 0;
  return ret;
}
