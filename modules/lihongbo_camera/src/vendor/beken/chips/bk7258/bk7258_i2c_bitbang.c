// AI-assisted: GPIO42/43 开漏软件 I²C 下半部，读取失败视为低电平
#include <nuttx/config.h>
#include <errno.h>
#include <nuttx/i2c/i2c_bitbang.h>
#include "bk7258_camera_plat.h"

#if !defined(CONFIG_I2C_BITBANG) || defined(CONFIG_I2C_BITBANG_NO_DELAY)
#  error "Camera requires timed I2C bitbang"
#endif

/* High means release, never drive against the slave's ACK. */

static void scl(struct i2c_bitbang_lower_dev_s *lower, bool high)
{
  (void)lower;
  bk7258_camera_od_release(CAM_SCL_PIN, high);
}

static void sda(struct i2c_bitbang_lower_dev_s *lower, bool high)
{
  (void)lower;
  bk7258_camera_od_release(CAM_SDA_PIN, high);
}

static bool read_scl(struct i2c_bitbang_lower_dev_s *lower)
{
  (void)lower;
  return bk7258_camera_input(CAM_SCL_PIN) > 0;
}

static bool read_sda(struct i2c_bitbang_lower_dev_s *lower)
{
  (void)lower;
  return bk7258_camera_input(CAM_SDA_PIN) > 0;
}

static void release_lines(struct i2c_bitbang_lower_dev_s *lower)
{
  sda(lower, true);
  scl(lower, true);
}

static const struct i2c_bitbang_lower_ops_s ops =
{
  .initialize = release_lines,
  .set_scl = scl, .get_scl = read_scl,
  .set_sda = sda, .get_sda = read_sda
};

int bk7258_camera_i2c(struct i2c_master_s **bus)
{
  /* Dedicated bus. No uninitialize in this bitbang API. Reuse across opens. */
  static struct i2c_bitbang_lower_dev_s lower = { .ops = &ops };
  static struct i2c_master_s *master;
  const unsigned int pins[] = { CAM_SCL_PIN, CAM_SDA_PIN };

  if (!bus)
    {
      return -EINVAL;
    }

  *bus = NULL;
  for (unsigned int i = 0; i < 2; i++)
    {
      int ret = bk7258_camera_mux(pins[i], CAM_GPIO); /* drop LCD_G2/B7 */
      if (ret == 0)
        {
          ret = bk7258_camera_od_init(pins[i]);
        }

      if (ret < 0)
        {
          return ret;
        }
    }

  release_lines(&lower);
  if (!read_scl(&lower) || !read_sda(&lower))
    {
      return -EBUSY;
    }

  if (!master)
    {
      master = i2c_bitbang_initialize(&lower);
    }

  *bus = master;
  return master ? 0 : -ENOMEM;
}
