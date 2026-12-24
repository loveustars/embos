// AI-assisted: BK7258 secure CP camera hooks. Hardware validation pending.

/* References below are to bekencorp/bk_avdk_smp 398cab28, CP paths
 * relative to cp/middleware/soc/bk7258 unless explicitly marked AP.
 * Single CP, exclusive camera pins and YUV master. AP must be parked.
 */

#include <nuttx/config.h>
#include <nuttx/arch.h>
#include <nuttx/irq.h>
#include <nuttx/spinlock.h>
#include <arch/barriers.h>
#include <arch/chip/irq.h>
#include <assert.h>
#include <errno.h>
#include "arm_internal.h"
#include "nvic.h"
#include "bk7258_camera_plat.h"

/* cp/include/soc/bk7258/reg_base.h:19-28,51,69,108. GPIO stride and
 * bits: soc/gpio_struct.h:23-44, hal/gpio_ll.h:122-153,182-195,232-234.
 * Bit 0 is live input. Never replay bit 13 (interrupt clear).
 */

#define GPIO(p)       (0x44000400u + 4u * (p))
#define PIN_IN        (1u << 0)
#define PIN_OUT       (1u << 1)
#define PIN_IE        (1u << 2)
#define PIN_OE_N      (1u << 3)
#define PIN_UP        (1u << 4)
#define PIN_PULL      (1u << 5)
#define PIN_ALT       (1u << 6)
#define PIN_IRQ       (1u << 12)
#define PIN_ACK       (1u << 13)
#define PIN_MODE      (PIN_OUT | PIN_IE | PIN_OE_N | PIN_UP | PIN_PULL | \
                       PIN_ALT | PIN_IRQ | PIN_ACK)

/* hal/gpio_ll.h:29-30,245-261, soc/gpio_reg.h:31-35,
 * soc/sys_reg.h:2021-2054. Slot indices per soc/gpio_map.h:55,57-67
 * and ../common/hal/gpio_hal.c:208-223. Realboard log 1285-1303
 * confirms low byte 0x48 for GPIO27 and DVP. Device IDs are not slots.
 */

#define MUX(p)        (0x440100c0u + 4u * ((p) / 8u))
#define SHIFT(p)      (4u * ((p) % 8u))
#define FIELD(p)      (15u << SHIFT(p))
#define AUXS_SLOT     1u
#define DVP_SLOT      0u
#define QSPI_IO3_SLOT 3u

/* soc/sys_reg.h:295,327-331,344,430-431,442-445,453-454,471-472,
 * 673,696-697. hal/sys_hal.c:2383-2413,2611-2618.
 * AP middleware/driver/sys_ctrl/sys_video_driver.c:62-86,299-355
 * votes for the shared JPEG clock as well as H264 and YUV.
 */

#define SYS_CIS       0x44010028u
#define CIS_SEL(x)    ((x) << 15)
#define CIS_DIV(x)    ((x) << 17)
#define CIS_FIELDS    (CIS_SEL(3u) | CIS_DIV(31u))
#define SYS_DEV       0x44010030u
#define JPEG_CLK      (1u << 28)
#define SYS_VIDEO     0x44010034u
#define H264_CLK      (1u << 0)
#define YUV_CLK       (1u << 3)
#define CIS_CLK       (1u << 9)
#define SYS_PWR       0x44010040u
#define VIDP_DOWN     (1u << 7)

/* AP middleware/soc/bk7258_ap/soc/yuv_buf_struct.h:28-44,
 * hal/yuv_buf_ll.h:28-42,50-58. No idle field at DEV_STATUS.
 */

#define YUV_GLOBAL    0x48020008u
#define YUV_RESET_N   (1u << 0)
#define YUV_CTRL      0x48020010u
#define YUV_ENABLE    (1u << 0)
#define FENCE_POLLS   128u

/* records/04, PSRAM_MEM_SLAB_DISPLAY, line 70. The board must reserve
 * the entire configured subrange before declaring it ready.
 */

#define WINDOW        ((uintptr_t)CONFIG_BK7258_CAMERA_PSRAM_BASE)
#define LIMIT         ((uintptr_t)CONFIG_BK7258_CAMERA_PSRAM_END)
#define LINE          32u
#define SLOT          (640u * 480u * 2u)
#define NSLOTS        4u
#define TAIL          UINT8_MAX

_Static_assert(WINDOW >= 0x60190000u && LIMIT <= 0x60700000u &&
               LIMIT > WINDOW && LIMIT - WINDOW >= NSLOTS * SLOT &&
               ((WINDOW | LIMIT | SLOT) & (LINE - 1)) == 0,
               "Invalid camera PSRAM window");
_Static_assert(BK7258_IRQ_YUVB == 74, "Unexpected CP IRQ mapping");

static const uint8_t g_pins[] =
{
  27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 42, 43, 49
};

struct pin_save_s
{
  uint32_t cfg;
  uint32_t mux;
};

static struct pin_save_s g_save[sizeof(g_pins)];
static bool g_claimed;
static bool g_cis;
static bool g_cis_owned;
static bool g_video;
static bool g_power_owned;
static bool g_jpeg_owned;
static uint32_t g_gates;
static bool g_quarantine;
static bool (*g_drained)(void);
static uint8_t g_runs[NSLOTS];  /* CP SRAM .bss, no payload headers */

uintptr_t bk7258_camera_soc_offset(void)
{
  return 0;
}

int bk7258_camera_irq(unsigned int source)
{
  /* soc/icu_map.h:88. PR #2 up_enable_irq handles CP ICU routing. */

  return source == 58 ? BK7258_IRQ_YUVB : -EINVAL;
}

void bk7258_camera_clear_pending(int irq)
{
  /* openVela dd92bcf4 arch/arm/src/arm_m/nvic.h:114,348. */

  if (irq == BK7258_IRQ_YUVB)
    {
      unsigned int n = irq - BK7258_IRQ_FIRST;
      putreg32(1u << (n & 31), NVIC_IRQ_CLRPEND(n));
    }
}

static bool bus_pin(unsigned int pin)
{
  return pin == CAM_SCL_PIN || pin == CAM_SDA_PIN;
}

static bool camera_pin(unsigned int pin)
{
  return (pin >= CAM_XCLK_PIN && pin <= 39) ||
         bus_pin(pin) || pin == CAM_POWER_PIN;
}

int bk7258_camera_claim(void)
{
  irqstate_t flags = enter_critical_section();
  int ret = -EBUSY;

  if (!g_claimed)
    {
      /* Snapshot only. A conflict anywhere leaves every pad untouched. */

      for (unsigned int i = 0; i < sizeof(g_pins); i++)
        {
          unsigned int pin = g_pins[i];
          uint32_t cfg = getreg32(GPIO(pin));
          uint32_t mux = getreg32(MUX(pin)) & FIELD(pin);

          if ((cfg & PIN_IRQ) ||
              (pin == CAM_XCLK_PIN && (cfg & PIN_ALT) &&
               mux == (QSPI_IO3_SLOT << SHIFT(pin))) ||
              (bus_pin(pin) &&
               (cfg & (PIN_ALT | PIN_OE_N | PIN_OUT)) == PIN_OUT))
            {
              goto out;
            }

          g_save[i].cfg = cfg & ~PIN_ACK;
          g_save[i].mux = mux;
        }

      g_claimed = true;
      ret = 0;
    }

out:
  leave_critical_section(flags);
  return ret;
}

void bk7258_camera_release(void)
{
  irqstate_t flags = enter_critical_section();

  if (g_claimed)
    {
      for (unsigned int i = 0; i < sizeof(g_pins); i++)
        {
          unsigned int pin = g_pins[i];

          modifyreg32(GPIO(pin), PIN_MODE, PIN_OE_N);
          modifyreg32(MUX(pin), FIELD(pin), g_save[i].mux);
          putreg32(g_save[i].cfg, GPIO(pin));
        }

      g_claimed = false;
    }

  leave_critical_section(flags);
}

static int pin_mode(unsigned int pin, uint32_t mode)
{
  irqstate_t flags = enter_critical_section();
  int ret = -EPERM;

  if (g_claimed)
    {
      modifyreg32(GPIO(pin), PIN_MODE, mode);
      ret = (getreg32(GPIO(pin)) & (PIN_MODE & ~PIN_ACK)) == mode ?
            0 : -EIO;
    }

  leave_critical_section(flags);
  return ret;
}

int bk7258_camera_mux(unsigned int pin, enum bk_cam_mux func)
{
  irqstate_t flags;
  unsigned int slot;
  int ret;

  if (!camera_pin(pin))
    {
      return -EINVAL;
    }

  if (func == CAM_GPIO)
    {
      return pin_mode(pin, PIN_OE_N);
    }

  if (pin == CAM_XCLK_PIN && func == CAM_CIS_AUXS)
    {
      slot = AUXS_SLOT;
    }
  else if (pin >= CAM_PCLK_PIN && pin <= 39 &&
           func == CAM_PCLK + pin - CAM_PCLK_PIN)
    {
      slot = DVP_SLOT;
    }
  else
    {
      return -EINVAL;
    }

  flags = enter_critical_section();
  ret = pin_mode(pin, PIN_OE_N);
  if (ret == 0)
    {
      modifyreg32(MUX(pin), FIELD(pin), slot << SHIFT(pin));
      if ((getreg32(MUX(pin)) & FIELD(pin)) != (slot << SHIFT(pin)))
        {
          ret = -EIO;
        }
      else
        {
          ret = pin_mode(pin, PIN_OE_N | PIN_ALT);
        }
    }

  leave_critical_section(flags);
  return ret;
}

int bk7258_camera_output(unsigned int pin, bool high)
{
  if (pin != CAM_RESET_PIN && pin != CAM_POWER_PIN)
    {
      return -EINVAL;
    }

  return pin_mode(pin, high ? PIN_OUT : 0);
}

int bk7258_camera_od_release(unsigned int pin, bool release)
{
  if (!bus_pin(pin))
    {
      return -EINVAL;
    }

  /* OE is active low. Both transitions write a zero output latch. */

  return pin_mode(pin, PIN_IE | (release ? PIN_OE_N | PIN_UP | PIN_PULL : 0));
}

int bk7258_camera_od_init(unsigned int pin)
{
  return bk7258_camera_od_release(pin, true);
}

int bk7258_camera_input(unsigned int pin)
{
  irqstate_t flags;
  int ret;

  if (!camera_pin(pin))
    {
      return -EINVAL;
    }

  flags = enter_critical_section();
  ret = g_claimed ? (int)(getreg32(GPIO(pin)) & PIN_IN) : -EPERM;
  leave_critical_section(flags);
  return ret;
}

/* AP bk_dvp.c:1487-1517 specifies 10 ms AFTER reset release only.
 * Conservative extra holds, not measured minima. PR #2 uses configured
 * loop delays (CONFIG_BOARD_LOOPSPERMSEC). 待上板用示波器复核并微调。
 */

void bk7258_camera_reset_delay(void)
{
  up_mdelay(10);
}

void bk7258_camera_xclk_settle(void)
{
  up_mdelay(10);
}

int bk7258_camera_cis_on(unsigned int sel, unsigned int div)
{
  irqstate_t flags;
  uint32_t fields;
  uint32_t saved;

  if (sel > 3 || div > 31)
    {
      return -EINVAL;
    }

  flags = enter_critical_section();
  fields = CIS_SEL(sel) | CIS_DIV(div);
  if (g_cis || ((getreg32(SYS_VIDEO) & CIS_CLK) &&
                (getreg32(SYS_CIS) & CIS_FIELDS) != fields))
    {
      leave_critical_section(flags);
      return -EBUSY;
    }

  g_cis_owned = !(getreg32(SYS_VIDEO) & CIS_CLK);
  if (g_cis_owned)
    {
      saved = getreg32(SYS_CIS) & CIS_FIELDS;
      modifyreg32(SYS_CIS, CIS_FIELDS, fields);
      modifyreg32(SYS_VIDEO, 0, CIS_CLK);
      if ((getreg32(SYS_CIS) & CIS_FIELDS) != fields ||
          !(getreg32(SYS_VIDEO) & CIS_CLK))
        {
          modifyreg32(SYS_VIDEO, CIS_CLK, 0);
          modifyreg32(SYS_CIS, CIS_FIELDS, saved);
          leave_critical_section(flags);
          return -EIO;
        }
    }

  g_cis = true;
  leave_critical_section(flags);
  return 0;
}

void bk7258_camera_cis_off(void)
{
  irqstate_t flags = enter_critical_section();

  /* AP dvp_common.c:28-75 leaves the divider programmed on close. */

  if (g_cis && g_cis_owned)
    {
      modifyreg32(SYS_VIDEO, CIS_CLK, 0);
    }

  g_cis = false;
  leave_critical_section(flags);
}

int bk7258_camera_yuv_on(void)
{
  irqstate_t flags = enter_critical_section();
  uint32_t gates = getreg32(SYS_VIDEO);

  if (g_quarantine || g_video || (gates & YUV_CLK))
    {
      leave_critical_section(flags);
      return g_quarantine ? -EIO : -EBUSY;
    }

  up_disable_irq(BK7258_IRQ_YUVB);
  g_power_owned = (getreg32(SYS_PWR) & VIDP_DOWN) != 0;
  g_jpeg_owned = !(getreg32(SYS_DEV) & JPEG_CLK);
  g_gates = (H264_CLK | YUV_CLK) & ~gates;

  /* Never replay +0x30 PHY or +0x40 BTSP/OFDM from the factory dump.
   * soc/sys_struct.h:235,351,356. No CP frequency change here.
   */

  modifyreg32(SYS_PWR, VIDP_DOWN, 0);
  UP_DSB();
  modifyreg32(SYS_DEV, 0, JPEG_CLK);
  modifyreg32(SYS_VIDEO, 0, g_gates);
  UP_DSB();
  g_video = true;
  if ((getreg32(SYS_PWR) & VIDP_DOWN) ||
      !(getreg32(SYS_DEV) & JPEG_CLK) ||
      (getreg32(SYS_VIDEO) & (H264_CLK | YUV_CLK)) != (H264_CLK | YUV_CLK))
    {
      bk7258_camera_yuv_off();
      leave_critical_section(flags);
      return -EIO;
    }

  leave_critical_section(flags);
  return 0;
}

void bk7258_camera_yuv_off(void)
{
  irqstate_t flags = enter_critical_section();

  if (g_video)
    {
      up_disable_irq(BK7258_IRQ_YUVB);
      modifyreg32(SYS_VIDEO, g_gates, 0);
      if (g_jpeg_owned)
        {
          modifyreg32(SYS_DEV, JPEG_CLK, 0);
        }

      if (g_power_owned)
        {
          modifyreg32(SYS_PWR, 0, VIDP_DOWN);
        }

      UP_DSB();
      g_video = false;
    }

  leave_critical_section(flags);
}

bool bk7258_camera_yuv_idle(void)
{
  /* Called under the DVP IRQ lock after clearing ENABLE. A CPU barrier
   * orders MMIO but cannot certify a different bus master's responses.
   * AP bk_dvp.c:692-717,733-787 uses VSYNC and EOF; neither proves a
   * mid-frame stop drained. DEV_STATUS reads zero even during capture.
   */

  UP_DSB();
  return g_video && g_drained && !(getreg32(YUV_CTRL) & YUV_ENABLE) &&
         g_drained();
}

void bk7258_camera_fence(uintptr_t target, size_t bytes)
{
  irqstate_t flags = enter_critical_section();

  /* Quarantine the entire pool (including target) until board reset.
   * AP yuv_buf_driver.c:62-78 stops, resets and gates. Hold reset here
   * and keep clocks running while outstanding writes retire. 待上板复核.
   */

  (void)target;
  (void)bytes;
  g_quarantine = true;
  up_disable_irq(BK7258_IRQ_YUVB);
  if (g_video)
    {
      modifyreg32(YUV_CTRL, YUV_ENABLE, 0);
      modifyreg32(YUV_GLOBAL, YUV_RESET_N, 0);
      UP_DSB();
      for (unsigned int i = 0; i < FENCE_POLLS; i++)
        {
          if (!(getreg32(YUV_GLOBAL) & YUV_RESET_N) &&
              bk7258_camera_yuv_idle())
            {
              UP_DSB();
              leave_critical_section(flags);
              return;
            }
        }

      modifyreg32(SYS_VIDEO, YUV_CLK, 0);
      UP_DSB();
    }

  PANIC();
  for (;;)
    {
      /* Never resume the upper half with an uncontained bus master. */
    }
}

int bk7258_camera_psram_set_ready(bool (*drained)(void))
{
  irqstate_t flags = enter_critical_section();

  if (g_video || g_quarantine)
    {
      leave_critical_section(flags);
      return -EBUSY;
    }

  for (unsigned int i = 0; i < NSLOTS; i++)
    {
      if (g_runs[i])
        {
          leave_critical_section(flags);
          return -EBUSY;
        }
    }

  g_drained = drained;
  leave_critical_section(flags);
  return 0;
}

bool bk7258_camera_psram_ready(void)
{
  irqstate_t flags = enter_critical_section();
  bool ready = g_drained != NULL && !g_quarantine;

  leave_critical_section(flags);
  return ready;
}

bool bk7258_camera_addr_is_dma_valid(uintptr_t start, size_t bytes)
{
  return bytes && !((start | bytes) & (LINE - 1)) &&
         start >= WINDOW && start < LIMIT && bytes <= LIMIT - start &&
         bk7258_camera_psram_ready();
}

void *bk7258_camera_psram_alloc(size_t alignment, size_t bytes)
{
  irqstate_t flags;
  void *ptr = NULL;
  unsigned int count;
  unsigned int run = 0;

  if (!bytes || (bytes & (LINE - 1)) || bytes > NSLOTS * SLOT ||
      alignment > LINE ||
      (alignment && (alignment & (alignment - 1))))
    {
      return NULL;
    }

  /* openVela dd92bcf4 drivers/video/v4l2_cap.c:2238-2256 requests
   * one contiguous extent for the entire MMAP queue.
   */

  count = (bytes + SLOT - 1) / SLOT;
  flags = enter_critical_section();
  if (g_drained && !g_quarantine)
    {
      for (unsigned int i = 0; i < NSLOTS; i++)
        {
          run = g_runs[i] ? 0 : run + 1;
          if (run == count)
            {
              unsigned int head = i + 1 - count;

              g_runs[head] = count;
              for (unsigned int j = head + 1; j <= i; j++)
                {
                  g_runs[j] = TAIL;
                }

              ptr = (void *)(WINDOW + head * SLOT);
              break;
            }
        }
    }

  leave_critical_section(flags);
  return ptr;
}

void bk7258_camera_psram_free(void *ptr)
{
  uintptr_t addr = (uintptr_t)ptr;
  unsigned int head;
  unsigned int count;
  irqstate_t flags;

  if (addr < WINDOW || addr >= WINDOW + NSLOTS * SLOT ||
      (addr - WINDOW) % SLOT)
    {
      return;
    }

  head = (addr - WINDOW) / SLOT;
  flags = enter_critical_section();
  count = g_runs[head];
  if (!g_quarantine && count != TAIL)
    {
      for (unsigned int i = 0; i < count; i++)
        {
          g_runs[head + i] = 0;
        }
    }

  leave_critical_section(flags);
}

#ifndef BK7258_CAMERA_CUSTOM_TIME
int bk7258_camera_gettime(struct timeval *tv)
{
  struct timespec ts;
  int ret;

  if (tv == NULL)
    {
      return -EINVAL;
    }

  ret = clock_gettime(CLOCK_MONOTONIC, &ts);
  if (ret == 0)
    {
      tv->tv_sec = ts.tv_sec;
      tv->tv_usec = ts.tv_nsec / 1000;
    }

  return ret;
}
#else
/* PR #2 beken_timerisr.c:25-49, 32 kHz periodic SysTick. Sample the
 * pending bit across CURRENT (arm_m/nvic.h:315,441,561-562,577).
 * One count = 31.25 us. T1 and bk_camtest T2 share this function.
 * Normal equal-priority IRQs only, no tickless mode or long IRQ masks.
 */

#  if CONFIG_USEC_PER_TICK != 10000 || defined(CONFIG_SCHED_TICKLESS)
#    error "Camera interpolation requires PR #2 10 ms periodic tick"
#  endif

int bk7258_camera_gettime(struct timeval *tv)
{
  static uint64_t last;
  struct timespec ts;
  irqstate_t flags;
  uint32_t pending;
  uint32_t current;
  uint64_t us;
  int ret;

  if (!tv)
    {
      return -EINVAL;
    }

  flags = enter_critical_section();
  ret = clock_gettime(CLOCK_MONOTONIC, &ts);
  if (ret == 0)
    {
      pending = getreg32(NVIC_INTCTRL) & NVIC_INTCTRL_PENDSTSET;
      current = getreg32(NVIC_SYSTICK_CURRENT);
      if (!pending && (getreg32(NVIC_INTCTRL) & NVIC_INTCTRL_PENDSTSET))
        {
          pending = 1;
          current = getreg32(NVIC_SYSTICK_CURRENT);
        }

      us = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
      if (pending)
        {
          us += CONFIG_USEC_PER_TICK;
        }

      if (current && current < 320)
        {
          us += (320 - current) * 1000000u / 32000u;
        }

      if (us > last)
        {
          last = us;
        }

      tv->tv_sec = last / 1000000;
      tv->tv_usec = last % 1000000;
    }

  leave_critical_section(flags);
  return ret;
}
#endif
