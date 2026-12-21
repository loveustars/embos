/* // AI-assisted: 主机测试最小 i2c_master.h 桩，已人工校验 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

#define I2C_SPEED_STANDARD 100000
#define I2C_M_READ         0x0001
#define I2C_M_NOSTOP       0x0040

struct i2c_msg_s
{
  uint32_t frequency;
  uint16_t addr;
  uint16_t flags;
  uint8_t *buffer;
  ssize_t length;
};

struct i2c_master_s;
struct i2c_ops_s
{
  int (*transfer)(struct i2c_master_s *dev, struct i2c_msg_s *msgs, int count);
};

struct i2c_master_s
{
  const struct i2c_ops_s *ops;
};

#define I2C_TRANSFER(d, m, c) ((d)->ops->transfer((d), (m), (c)))
