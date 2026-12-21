/* // AI-assisted: 主机测试最小 i2c_bitbang.h 桩，已人工校验 */
#pragma once
#include <stdbool.h>
#include <nuttx/i2c/i2c_master.h>

struct i2c_bitbang_lower_dev_s;
struct i2c_bitbang_lower_ops_s
{
  void (*initialize)(struct i2c_bitbang_lower_dev_s *lower);
  void (*set_scl)(struct i2c_bitbang_lower_dev_s *lower, bool high);
  void (*set_sda)(struct i2c_bitbang_lower_dev_s *lower, bool high);
  bool (*get_scl)(struct i2c_bitbang_lower_dev_s *lower);
  bool (*get_sda)(struct i2c_bitbang_lower_dev_s *lower);
};

struct i2c_bitbang_lower_dev_s
{
  const struct i2c_bitbang_lower_ops_s *ops;
};

struct i2c_master_s *i2c_bitbang_initialize(struct i2c_bitbang_lower_dev_s *lower);
