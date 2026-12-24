// AI-assisted: MMIO and IRQ regression for five real BK7258 drivers.
#include <setjmp.h>
#include <nuttx/irq.h>
#include <nuttx/cache.h>
#include "arm_internal.h"
#include "nvic.h"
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

#define SYS         0x44010000u
#define GPIO        0x44000400u
#define YUV         0x48020000u
#define FRAME       614400u
#define BASE        0x60190000u
#define END         0x60700000u
#define REG(o)      g_sys[(o) / 4]
#define RX(o)       g_yuv[(o) / 4]

static uint32_t g_gpio[64];
static uint32_t g_sys[64];
static uint32_t g_yuv[16];
static unsigned int g_depth;
static unsigned int g_delays;
static bool g_sda_stuck_low;
static bool g_masked;
static bool g_fail_stop;
static unsigned int g_barriers;
static unsigned int g_polls;
static unsigned int g_busy;
static unsigned int g_flush;
static unsigned int g_inval;
static unsigned int g_pending;
static unsigned int g_reads;
static bool g_rmw;
static uintptr_t g_drop;
static xcpt_t g_isr;
static void *g_arg;
static jmp_buf g_escape;
static struct imgdata_s *g_data;
static struct i2c_bitbang_lower_dev_s *g_lower;
static uint32_t g_current;
static uint32_t g_pendst;

#ifdef BK7258_CAMERA_CUSTOM_TIME
/* Test build redirects only the OS time source to a frozen tick. */

int host_clock_gettime(clockid_t id, struct timespec *ts)
{
  CHECK(id == CLOCK_MONOTONIC && g_depth);
  ts->tv_sec = 10;
  ts->tv_nsec = 990000000;
  return 0;
}
#endif

irqstate_t enter_critical_section(void)
{
  return g_depth++;
}

void leave_critical_section(irqstate_t flags)
{
  CHECK(g_depth == flags + 1);
  g_depth--;
}

void up_mdelay(unsigned int ms)
{
  CHECK(ms == 10 && !g_depth);
  g_delays++;
}

int irq_attach(int irq, xcpt_t handler, void *arg)
{
  CHECK(irq == 74 && g_masked && !g_isr);
  g_isr = handler;
  g_arg = arg;
  return 0;
}

void irq_detach(int irq)
{
  CHECK(irq == 74 && g_masked);
  g_isr = NULL;
}

void up_disable_irq(int irq)
{
  CHECK(irq == 74);
  g_masked = true;
}

void up_enable_irq(int irq)
{
  CHECK(irq == 74 && g_isr && g_depth);
  g_masked = false;
}

void host_dsb(void)
{
  CHECK(g_depth);
  g_barriers++;
}

_Noreturn void host_panic(void)
{
  CHECK(g_fail_stop && g_depth && g_masked);
  longjmp(g_escape, 1);
}

static bool drained(void)
{
  CHECK(g_depth && g_masked && !(RX(0x10) & 1) && g_barriers);
  return ++g_polls > g_busy;
}

void up_flush_dcache(uintptr_t start, uintptr_t end)
{
  CHECK(start >= BASE && end <= END && end - start == FRAME);
  CHECK(!(start & 31) && g_masked && g_depth);
  g_flush++;
}

void up_invalidate_dcache(uintptr_t start, uintptr_t end)
{
  CHECK(start == BASE + g_inval * FRAME && end - start == FRAME);
  CHECK(g_masked && g_depth && g_polls > g_busy);
  g_inval++;
}

static unsigned int pad(uintptr_t addr)
{
  unsigned int pin = (addr - GPIO) / 4;

  CHECK(g_depth && ((pin >= 27 && pin <= 39) ||
                    pin == 42 || pin == 43 || pin == 49));
  return pin;
}

uint32_t getreg32(uintptr_t addr)
{
  CHECK(!(addr & 3));
  if (addr >= GPIO && addr < GPIO + sizeof(g_gpio))
    {
      unsigned int pin = pad(addr);
      uint32_t cfg = g_gpio[pin];

      if ((pin == 42 || pin == 43) && (cfg & 0x3c) == 0x3c &&
          !(pin == 43 && g_sda_stuck_low))
        {
          return cfg | 1;
        }

      return cfg & ~1u;
    }

  if (addr >= SYS && addr < SYS + sizeof(g_sys))
    {
      CHECK(g_depth);
      return REG(addr - SYS);
    }

  if (addr == NVIC_INTCTRL)
    {
      return g_pendst;
    }

  if (addr == NVIC_SYSTICK_CURRENT)
    {
      return g_current;
    }

  CHECK(addr >= YUV && addr < YUV + sizeof(g_yuv));
  CHECK(addr != YUV + 0x0c && (REG(0x34) & 8));
  g_reads += addr == YUV + 0x28;
  return RX(addr - YUV);
}

void putreg32(uint32_t value, uintptr_t addr)
{
  CHECK(!(addr & 3));
  if (addr == 0xe000e284u)
    {
      CHECK(value == (1u << 26));
      g_pending++;
    }
  else if (addr >= GPIO && addr < GPIO + sizeof(g_gpio))
    {
      unsigned int pin = pad(addr);

      CHECK(!(value & (1u << 13)));
      if (pin == 42 || pin == 43)
        {
          CHECK((value & 0x4a) != 2);
        }

      g_gpio[pin] = value & ~1u;
    }
  else if (addr >= SYS && addr < SYS + sizeof(g_sys))
    {
      CHECK(g_depth && g_rmw);
      REG(addr - SYS) = value;
    }
  else
    {
      CHECK(addr >= YUV && addr < YUV + sizeof(g_yuv));
      CHECK((REG(0x34) & 8) && addr != YUV + 0x0c);
      if (addr == YUV + 0x28)
        {
          RX(0x28) &= ~value;
        }
      else
        {
          if (addr == YUV + 8 && !(value & 1))
            {
              memset(g_yuv, 0, sizeof(g_yuv));
            }

          RX(addr - YUV) = value;
        }
    }
}

void modifyreg32(uintptr_t addr, uint32_t clearbits, uint32_t setbits)
{
  uint32_t mask = clearbits | setbits;

  CHECK(g_depth && !g_rmw);
  if (addr >= SYS && addr < SYS + sizeof(g_sys))
    {
      switch (addr - SYS)
        {
          case 0x28: CHECK(!(mask & ~0x3f8000u)); break;
          case 0x30: CHECK(!(mask & ~0x10000000u)); break;
          case 0x34: CHECK(!(mask & ~0x209u)); break;
          case 0x40: CHECK(!(mask & ~0x80u)); break;
          case 0xcc: CHECK(!(mask & 0xfffu)); break;
          case 0xd0: break;
          case 0xd4: CHECK(!(mask & ~0xff00u)); break;
          case 0xd8: CHECK(!(mask & ~0xf0u)); break;
          default: CHECK(false);
        }
    }

  g_rmw = true;
  if (addr == g_drop)
    {
      g_drop = 0;
    }
  else
    {
      putreg32((getreg32(addr) & ~clearbits) | setbits, addr);
    }

  g_rmw = false;
}

static unsigned int g_i2c_xfers;
static unsigned int g_i2c_fail_at;
static bool g_wrong_id;
static bool g_short_xfer;
static uint8_t g_page;
static uint8_t g_reg_p0[256];

static struct imgsensor_s *g_reg_sensor;
static char g_reg_path[32];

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
  g_lower = lower;
  lower->ops->initialize(lower);
  CHECK(lower->ops->get_scl(lower) && lower->ops->get_sda(lower));
  return &master;
}

int capture_register(const char *devpath, struct imgdata_s *data,
                     struct imgsensor_s **sensors, size_t sensor_num)
{
  CHECK(devpath && data && data->ops && sensors && sensor_num == 1);
  if (!sensors[0]->ops->is_available(sensors[0]))
    {
      return -ENODEV;
    }

  strncpy(g_reg_path, devpath, sizeof(g_reg_path) - 1);
  g_data = data;
  g_reg_sensor = sensors[0];
  return 0;
}

static void test_board_and_sensor(void)
{
  /* 1. Bus stuck low must fail probe cleanly and roll back power/pins */
  g_sda_stuck_low = true;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  CHECK(!g_gpio[49] && !g_gpio[28] && !(REG(0x34) & 512));
  g_sda_stuck_low = false;

  /* 2. Wrong Chip ID must reject registration and power off */
  g_wrong_id = true;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  CHECK(!g_gpio[49] && !g_gpio[28] && !(REG(0x34) & 512));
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
  CHECK(!g_gpio[49] && !g_gpio[28] && !(REG(0x34) & 512));
  /* Idempotent re-init */
  CHECK(bk7258_camera_initialize() == 0);
  puts("PASS board pinmux/power/rollback + bitbang I2C + /dev/video0 register");

  /* 5. First open: mid-table I2C failure must roll back cleanly */
  g_i2c_fail_at = g_i2c_xfers + 5;
  CHECK(g_reg_sensor->ops->init(g_reg_sensor) < 0);
  CHECK(!g_gpio[49] && !g_gpio[28] && !(REG(0x34) & 512));
  g_i2c_fail_at = 0;

  /* 6. Clean open writes full 585+40+17 tables and passes page-0 readback */
  CHECK(g_reg_sensor->ops->init(g_reg_sensor) == 0);
  CHECK((g_gpio[49] & 2) && (g_gpio[28] & 2));
  CHECK((REG(0x28) & 0x3f8000) == 0x278000 && (REG(0x34) & 512));
  CHECK(g_delays && g_delays % 3 == 0);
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
  CHECK(!g_gpio[49] && !g_gpio[28] && !(REG(0x34) & 512));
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

static void test_clocks(void)
{
  CHECK(bk7258_camera_soc_offset() == 0);
  CHECK(bk7258_camera_irq(58) == 74 && bk7258_camera_irq(74) == -EINVAL);
  bk7258_camera_clear_pending(58);
  bk7258_camera_clear_pending(74);
  CHECK(g_pending == 1);
  REG(0x28) = 12;
  REG(0x30) = 0xc70a8095;
  REG(0x40) = 0x60000480;
  g_drop = SYS + 0x34;
  CHECK(bk7258_camera_cis_on(3, 19) == -EIO);
  CHECK(REG(0x28) == 12 && !REG(0x34));
  g_drop = SYS + 0x30;
  CHECK(bk7258_camera_yuv_on() == -EIO);
  CHECK(REG(0x40) == 0x60000480 && !REG(0x34));
  CHECK(bk7258_camera_cis_on(4, 19) == -EINVAL);
  CHECK(bk7258_camera_cis_on(3, 32) == -EINVAL);
  CHECK(bk7258_camera_cis_on(3, 19) == 0);
  CHECK(REG(0x28) == 0x27800c && REG(0x34) == 512);
  CHECK(bk7258_camera_cis_on(3, 19) == -EBUSY);
  CHECK(bk7258_camera_yuv_on() == 0);
  CHECK(bk7258_camera_yuv_on() == -EBUSY);
  CHECK(REG(0x30) == 0xd70a8095 && REG(0x34) == 0x209);
  CHECK(REG(0x40) == 0x60000400);
  puts("PASS camera alone 0027800c d70a8095 00000209 60000400");

  /* Separate, simulated non-camera votes from the factory trace. */

  REG(0x30) |= 0x08000000;
  REG(0x40) |= 0x2100;
  CHECK(REG(0x28) == 0x27800c && REG(0x30) == 0xdf0a8095);
  CHECK(REG(0x34) == 0x209 && REG(0x40) == 0x60002500);
  bk7258_camera_yuv_off();
  CHECK(REG(0x34) == 512);
  bk7258_camera_cis_off();
  CHECK(REG(0x28) == 0x27800c && REG(0x30) == 0xcf0a8095);
  CHECK(REG(0x34) == 0 && REG(0x40) == 0x60002580);
  puts("PASS factory replay with external PHY/BTSP/OFDM differences");
  puts("     run 0027800c df0a8095 00000209 60002500");
  puts("   close 0027800c cf0a8095 00000000 60002580");

  REG(0x34) = 0x221;
  REG(0x30) = 0xff0a8095;
  REG(0x40) = 0x60002500;
  CHECK(bk7258_camera_cis_on(1, 1) == -EBUSY);
  CHECK(bk7258_camera_cis_on(3, 19) == 0);
  CHECK(bk7258_camera_yuv_on() == 0);
  bk7258_camera_yuv_off();
  bk7258_camera_cis_off();
  CHECK(REG(0x34) == 0x221 && REG(0x30) == 0xff0a8095);
  CHECK(REG(0x40) == 0x60002500);
  REG(0x34) = 0;
  puts("PASS inherited votes, IRQ 74 and NVIC W1C bit 26");
}

static void test_pins(void)
{
  uint32_t saved[64];
  uint32_t mux[7];
  struct i2c_master_s *bus;

  for (unsigned int i = 0; i < 64; i++)
    {
      g_gpio[i] = 0x10008 | ((i & 3) << 8);
    }

  for (unsigned int i = 0; i < 7; i++)
    {
      REG(0xc0 + i * 4) = 0x76543210u + i;
    }

  g_gpio[49] |= 1u << 12;
  CHECK(bk7258_camera_claim() == -EBUSY);
  g_gpio[49] &= ~(1u << 12);
  memcpy(saved, g_gpio, sizeof(saved));
  memcpy(mux, &REG(0xc0), sizeof(mux));
  g_drop = SYS + 0xd0;
  CHECK(bk7258_camera_initialize() == -ENODEV);
  CHECK(!g_drop && !memcmp(saved, g_gpio, sizeof(saved)));
  CHECK(!memcmp(mux, &REG(0xc0), sizeof(mux)));
  g_delays = 0;
  CHECK(bk7258_camera_mux(27, CAM_CIS_AUXS) == -EPERM);
  CHECK(bk7258_camera_claim() == 0);
  CHECK(bk7258_camera_claim() == -EBUSY);
  for (unsigned int i = 0; i < 64; i++)
    {
      if ((i >= 27 && i <= 39) || i == 42 || i == 43 || i == 49)
        {
          continue;
        }

      CHECK(bk7258_camera_mux(i, CAM_GPIO) == -EINVAL);
      CHECK(bk7258_camera_output(i, true) == -EINVAL);
      CHECK(bk7258_camera_od_init(i) == -EINVAL);
      CHECK(bk7258_camera_od_release(i, true) == -EINVAL);
      CHECK(bk7258_camera_input(i) == -EINVAL);
    }

  CHECK(bk7258_camera_mux(UINT32_MAX, CAM_GPIO) == -EINVAL);
  CHECK(bk7258_camera_mux(27, CAM_PCLK) == -EINVAL);
  CHECK(bk7258_camera_output(43, true) == -EINVAL);
  CHECK(bk7258_camera_mux(27, CAM_CIS_AUXS) == 0);
  CHECK((REG(0xcc) & 0xf000) == 0x1000 && (g_gpio[27] & 0xfe) == 0x48);
  CHECK(bk7258_camera_output(28, false) == 0);
  CHECK(bk7258_camera_output(49, true) == 0);
  for (unsigned int i = 29; i <= 39; i++)
    {
      CHECK(bk7258_camera_mux(i, CAM_PCLK + i - 29) == 0);
      CHECK((g_gpio[i] & 0xfe) == 0x48);
    }

  CHECK(!(REG(0xcc) & 0xfff00000) && REG(0xd0) == 0);
  g_sda_stuck_low = true;
  CHECK(bk7258_camera_i2c(&bus) == -EBUSY && !bus);
  g_sda_stuck_low = false;
  CHECK(bk7258_camera_i2c(&bus) == 0 && bus);
  g_lower->ops->set_sda(g_lower, false);
  CHECK((g_gpio[43] & 0x7e) == 4 && !g_lower->ops->get_sda(g_lower));
  g_lower->ops->set_scl(g_lower, false);
  CHECK((g_gpio[42] & 0x7e) == 4);
  g_lower->ops->set_sda(g_lower, true);
  g_sda_stuck_low = true;
  g_lower->ops->set_scl(g_lower, true);
  CHECK((g_gpio[42] & 0x7e) == 0x3c && (g_gpio[43] & 0x7e) == 0x3c);
  CHECK(!g_lower->ops->get_sda(g_lower) && g_lower->ops->get_scl(g_lower));
  g_sda_stuck_low = false;
  CHECK(g_lower->ops->get_sda(g_lower));

  /* A neighbouring LCD field changed after claim. */

  REG(0xcc) ^= 0xf;
  mux[3] ^= 0xf;
  bk7258_camera_release();
  bk7258_camera_release();
  CHECK(!memcmp(saved, g_gpio, sizeof(saved)));
  CHECK(!memcmp(mux, &REG(0xc0), sizeof(mux)));
  memset(g_gpio, 0, sizeof(g_gpio));
  puts("PASS 16 pads, LCD rejection, rollback, open drain ACK and EBUSY");
}

static void test_pool(void)
{
  void *p[4];
  irqstate_t flags = enter_critical_section();

  CHECK(!bk7258_camera_psram_ready());
  CHECK(!bk7258_camera_psram_alloc(32, FRAME));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE, FRAME));
  CHECK(bk7258_camera_psram_set_ready(drained) == 0);
  CHECK(bk7258_camera_addr_is_dma_valid(BASE, END - BASE));
  CHECK(bk7258_camera_addr_is_dma_valid(END - 32, 32));
  CHECK(!bk7258_camera_addr_is_dma_valid(END - 32, 64));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE - 32, FRAME));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE, 0));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE, 33));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE + 1, FRAME));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE, SIZE_MAX - 31));
  CHECK(!bk7258_camera_addr_is_dma_valid(UINTPTR_MAX - 31, 32));
  CHECK(!bk7258_camera_addr_is_dma_valid(0x2806ec00, FRAME));
  CHECK(!bk7258_camera_addr_is_dma_valid(BASE + 0x10000000, FRAME));
  CHECK(!bk7258_camera_psram_alloc(3, FRAME));
  CHECK(!bk7258_camera_psram_alloc(64, FRAME));
  CHECK(!bk7258_camera_psram_alloc(32, 0));
  CHECK(!bk7258_camera_psram_alloc(32, SIZE_MAX));
  for (unsigned int i = 0; i < 4; i++)
    {
      p[i] = bk7258_camera_psram_alloc(32, FRAME);
      CHECK((uintptr_t)p[i] == BASE + FRAME * i);
    }

  CHECK(!bk7258_camera_psram_alloc(32, FRAME));
  CHECK(bk7258_camera_psram_set_ready(NULL) == -EBUSY);
  bk7258_camera_psram_free(p[1]);
  bk7258_camera_psram_free(p[1]);
  CHECK(!bk7258_camera_psram_alloc(32, FRAME * 2));
  CHECK(bk7258_camera_psram_alloc(32, FRAME) == p[1]);
  for (unsigned int i = 0; i < 4; i++)
    {
      bk7258_camera_psram_free(p[i]);
    }

  CHECK(bk7258_camera_psram_alloc(32, FRAME * 4) == p[0]);
  bk7258_camera_psram_free(p[1]);
  bk7258_camera_psram_free((void *)(uintptr_t)(BASE + 32));
  CHECK(!bk7258_camera_psram_alloc(32, FRAME));
  bk7258_camera_psram_free(p[0]);
  CHECK(bk7258_camera_psram_set_ready(NULL) == 0);
  CHECK(bk7258_camera_psram_set_ready(drained) == 0);
  leave_critical_section(flags);
  puts("PASS PSRAM guard, half-open range, nested IRQ and contiguous slots");
}

static imgdata_format_t g_fmt = {640, 480, IMGDATA_PIX_FMT_UYVY};
static imgdata_interval_t g_iv = {1, 20};
static unsigned int g_calls;
static unsigned int g_errors;

static int arm(uintptr_t addr, uint32_t size)
{
  return g_data->ops->set_buf(g_data, 1, &g_fmt, (uint8_t *)addr, size);
}

static int complete(uint8_t result, uint32_t bytes,
                    const struct timeval *ts, void *arg)
{
  CHECK(arg == g_data && g_masked && !g_depth && !(RX(0x10) & 1));
  CHECK(g_inval == ++g_calls);
  if (result)
    {
      CHECK(!bytes && !ts->tv_sec && !ts->tv_usec);
      g_errors++;
    }
  else
    {
      CHECK(bytes == FRAME && (ts->tv_sec || ts->tv_usec));
    }

  if (g_calls == 3)
    {
      return g_data->ops->stop_capture(g_data);
    }

  return arm(BASE + FRAME * g_calls, FRAME);
}

static void fire(uint32_t status)
{
  unsigned int before = g_reads;

  CHECK(!g_masked && g_isr);
  RX(0x28) = status;
  CHECK(g_isr(74, NULL, g_arg) == 0);
  CHECK(!g_depth && !RX(0x28) && g_reads == before + 1);
}

static int start_frame(void)
{
  return g_data->ops->start_capture(g_data, 1, &g_fmt, &g_iv,
                                    complete, g_data);
}

static void test_dvp(void)
{
  const struct imgdata_ops_s *ops = g_data->ops;
  void *pool;

  CHECK(g_reg_sensor->ops->init(g_reg_sensor) == 0);
  CHECK(ops->init(g_data) == 0 && g_masked && g_isr);
  CHECK(!ops->alloc(g_data, 3, FRAME));
  CHECK(!ops->alloc(g_data, 64, FRAME));
  CHECK(!ops->alloc(g_data, 32, FRAME - 1));
  pool = ops->alloc(g_data, 32, 4 * FRAME);
  CHECK((uintptr_t)pool == BASE);
  CHECK(arm(BASE, FRAME) == 0);
  CHECK(arm(BASE, FRAME - 1) == -EINVAL);
  CHECK(start_frame() == -EINVAL);
  CHECK(arm(BASE + 1, FRAME) == -EINVAL);
  CHECK(arm(END - FRAME + 32, FRAME) == -EINVAL);
  CHECK(arm(END - FRAME, FRAME + 32) == -EINVAL);
  CHECK(arm(BASE, FRAME + 1) == -EINVAL);
  CHECK(arm(UINT32_MAX - 31, FRAME) == -EINVAL);
  CHECK(arm(BASE, FRAME) == 0 && start_frame() == 0);
  CHECK(RX(8) == 3 && RX(0x10) == 0x80601 && RX(0x14) == 0x9603c50);
  CHECK(RX(0x20) == BASE && RX(0x30) == BASE && RX(0x34) == 0x78a0);
  CHECK(arm(BASE + FRAME, FRAME) == -EINVAL);
  fire(1);
  CHECK(!g_calls);
  fire(2);
  CHECK(g_calls == 1 && !g_errors && g_flush == 2);
  CHECK(RX(0x20) == BASE + FRAME && RX(0x30) == RX(0x20));
  fire(0x13);
  CHECK(g_calls == 1 && RX(0x24) == 1 && !(RX(0x10) & 1));
  fire(1);
  CHECK(g_calls == 2 && g_errors == 1 && g_flush == 3);
  CHECK(RX(0x20) == BASE + FRAME * 2 && RX(0x10) == 0x80601);
  fire(2);
  CHECK(g_calls == 3 && g_masked && !(RX(0x10) & 1));
  ops->free(g_data, pool);
  CHECK(ops->uninit(g_data) == 0 && !g_isr);
  CHECK(g_reg_sensor->ops->uninit(g_reg_sensor) == 0);
  puts("PASS ISR EOF rearm, ERROR > EOF, VSYNC, callback stop, D4/cache");

  CHECK(g_reg_sensor->ops->init(g_reg_sensor) == 0);
  CHECK(ops->init(g_data) == 0);
  pool = ops->alloc(g_data, 0, FRAME);
  CHECK((uintptr_t)pool == BASE);
  CHECK(arm(BASE, FRAME) == 0 && start_frame() == 0);
  g_polls = 0;
  g_busy = g_fail_stop ? 1000 : 129;
  if (setjmp(g_escape))
    {
      CHECK(g_polls == 256 && !(REG(0x34) & 8));
      CHECK(!bk7258_camera_psram_ready() && g_calls == 3);
      puts("PASS persistent outstanding writes -> reset, gate, PANIC trapped");
      return;
    }

  CHECK(ops->stop_capture(g_data) == -ETIMEDOUT);
  CHECK(!g_fail_stop && g_polls == 130 && !(RX(8) & 1) && g_masked);
  CHECK(!bk7258_camera_psram_ready() && g_calls == 3);
  CHECK(start_frame() == -EBUSY && arm(BASE, FRAME) == -EINVAL);
  ops->free(g_data, pool);
  CHECK(ops->uninit(g_data) == -ETIMEDOUT);
  CHECK(g_reg_sensor->ops->uninit(g_reg_sensor) == 0);
  CHECK(bk7258_camera_psram_set_ready(drained) == -EBUSY);
  CHECK(!bk7258_camera_psram_alloc(32, FRAME));
  CHECK(bk7258_camera_yuv_on() == -EIO);
  puts("PASS timeout -> fence, late drain, permanent quarantine");
}

int main(int argc, char **argv)
{
  struct timeval first;
  struct timeval second;

  g_fail_stop = argc == 2 && !strcmp(argv[1], "fail-stop");
  test_clocks();
  test_pins();
  test_pool();
  test_board_and_sensor();
  test_realboard_uyvy_sample();
  CHECK(bk7258_camera_gettime(NULL) == -EINVAL);
  g_current = 1;
  CHECK(bk7258_camera_gettime(&first) == 0);
  g_current = 319;
  g_pendst = NVIC_INTCTRL_PENDSTSET;
  CHECK(bk7258_camera_gettime(&second) == 0);
  CHECK(timercmp(&second, &first, >=));
#ifdef BK7258_CAMERA_CUSTOM_TIME
  CHECK(first.tv_sec == 10 && first.tv_usec == 999968);
  CHECK(second.tv_sec == 11 && second.tv_usec == 31);
  puts("PASS SysTick pending wrap: 10.999968 -> 11.000031");
#endif
  g_pendst = 0;
  CHECK(bk7258_camera_gettime(&first) == 0);
  CHECK(timercmp(&first, &second, >=));
  test_dvp();
  CHECK(g_fail_stop || !g_depth);
  puts("ALL PORTABLE HOST CHECKS PASSED");
  return 0;
}
