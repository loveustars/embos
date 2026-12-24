// AI-assisted: BK7258 YUV_BUF 纯 UYVY 接收与安全停流，CP/CPU0
/* BK7258 CP, bk_avdk_smp 398cab28. No JPEG, H264 or general DMA.
 * One CPU, normal maskable IRQ, no deferred completion or blocking I2C.
 */

#include <nuttx/config.h>
#include <nuttx/arch.h>
#include <nuttx/irq.h>
#include <nuttx/spinlock.h>
#include <nuttx/cache.h>
#include <errno.h>
#include "arm_internal.h"
#include "bk7258_camera_plat.h"

#define YUV_BASE     0x48020000u /* reg_base.h:108 + SOC_ADDR_OFFSET */
#define GLOBAL       0x08u       /* yuv_buf_struct.h:28-36 */
#define RESET_N      (1u << 0)   /* yuv_buf_struct.h:31, yuv_buf_ll.h:28-41 */
#define CLKG_BYPASS  (1u << 1)   /* yuv_buf_struct.h:32, yuv_buf_ll.h:42 */
#define CTRL         0x10u       /* yuv_buf_reg.h:23 */
#define ENABLE       (1u << 0)   /* yuv_buf_struct.h:44, yuv_buf_ll.h:50-58 */
/* SDK sensor selector 0, kept as probed. PSRAM byte order is U Y V Y. */
#define INPUT_YUYV   (0u << 2)   /* yuv_buf_struct.h:46, hal_yuv_buf_types.h:25 */
#define EDGE_DETECT  (1u << 9)   /* yuv_buf_struct.h:52, yuv_buf_hal.c:58 */
/* CTRL[11:10] yuv_buf_struct.h:53, yuv_buf_reg.h:25-28.
 * hal_yuv_buf_types.h:39 YUV_MCLK_DIV_6 = 1. DevKit CTRL = 0x00080601.
 */
#define MCLK_DIV6    (1u << 10)
#define SOI_POS      (1u << 19)  /* yuv_buf_struct.h:61, yuv_buf_ll.h:105-108 */
#define PIXEL        0x14u       /* yuv_buf_struct.h:67-75 */
#define Y_SHIFT      8u          /* yuv_buf_struct.h:70-71 */
#define BLOCK_SHIFT  16u         /* yuv_buf_struct.h:72, yuv_buf_hal.c:34 */
#define EM_BASE      0x20u       /* yuv_buf_struct.h:99-100, yuv_buf_ll.h:95-98 */
#define INT_EN       0x24u       /* yuv_buf_struct.h:102-117 */
#define INT_STATUS   0x28u       /* yuv_buf_reg.h:30, yuv_buf_ll.h:235-243 */
#define VSYNC_NEG    (1u << 0)   /* yuv_buf_struct.h:105,122 */
#define YUV_ARV      (1u << 1)   /* yuv_buf_struct.h:106,123 */
#define FIFO_FULL    (1u << 4)   /* yuv_buf_struct.h:109,126 */
#define SENSOR_ERR   (1u << 6)   /* yuv_buf_struct.h:111,128 */
#define H264_ERR     (1u << 7)   /* yuv_buf_struct.h:112,129 */
#define ENCODER_SLOW (1u << 8)   /* yuv_buf_struct.h:113,130 */
#define INT_MASKS    0x2cu       /* yuv_buf_struct.h:136-147 */
#define ERR_MASKS    (15u << 2)  /* yuv_buf_struct.h:139-143, yuv_buf_hal.c:208-215 */
#define EMR_BASE     0x30u       /* yuv_buf_struct.h:149-150, yuv_buf_ll.h:315-318 */
#define RESIZE       0x34u       /* yuv_buf_struct.h:152-161 */
#define RX_SHIFT     1u          /* yuv_buf_struct.h:156 */
#define RY_SHIFT     9u          /* yuv_buf_struct.h:157 */
#define ERRORS (FIFO_FULL | SENSOR_ERR | H264_ERR | ENCODER_SLOW) /* yuv_buf_struct.h:126-130 */

#define LINE 32u
#define IDLE_POLLS 128u /* Bounded ISR poll budget. Calibrate with P0. */

enum stream_state_e { OFF, RUNNING, STOPPING };
enum buf_state_e { IDLE, ARMED, WRITING };

struct dvp_s
{
  struct imgdata_s data;
  struct gc2145_s *sensor;
  uintptr_t base;
  int irq;
  bool online;
  bool fault;
  bool recovering;
  bool publishing;
  enum stream_state_e stream_state;
  enum buf_state_e buf_state;
  uint32_t generation;
  uint32_t target_generation;
  uintptr_t target;
  uint32_t bytes;
  imgdata_format_t format;
  imgdata_capture_t complete;
  void *arg;
  struct timeval eof;
  struct timeval published;
};

static inline uint32_t rd(struct dvp_s *d, unsigned int offset)
{
  return getreg32(d->base + offset);
}

static inline void wr(struct dvp_s *d, unsigned int offset, uint32_t value)
{
  putreg32(value, d->base + offset);
}

static void reset_yuv(struct dvp_s *d)
{
  uint32_t v = rd(d, GLOBAL);
  wr(d, GLOBAL, v & ~RESET_N);
  wr(d, GLOBAL, v | RESET_N);
  wr(d, GLOBAL, v | RESET_N | CLKG_BYPASS);
}

static int layout(uint8_t n, const imgdata_format_t *f, uint32_t *bytes)
{
  if (n != 1 || !f || f->pixelformat != IMGDATA_PIX_FMT_UYVY)
    {
      return -EINVAL;
    }

  uint32_t w = f->width;
  uint32_t h = f->height;
  if (!w || !h || (w & 7) || (h & 7) || w / 8 > 255 || h / 8 > 255 ||
      w > UINT32_MAX / 2 || h > UINT32_MAX / (w * 2) ||
      w != 640 || h != 480)
    {
      return -EINVAL;
    }

  *bytes = w * 2 * h;
  return 0;
}

static int validate(struct imgdata_s *data, uint8_t n, imgdata_format_t *f,
                    imgdata_interval_t *t)
{
  uint32_t bytes;
  (void)data;
  if (!t || t->numerator != 1 || t->denominator != CONFIG_VIDEO_GC2145_FPS)
    {
      return -EINVAL;
    }

  return layout(n, f, &bytes);
}

static bool valid_range(uintptr_t addr, uint32_t bytes)
{
  return addr && bytes && !((addr | bytes) & (LINE - 1)) &&
         addr <= UINT32_MAX - bytes &&
         bk7258_camera_addr_is_dma_valid(addr, bytes);
}

static void forget(struct dvp_s *d)
{
  d->buf_state = IDLE;
  d->target = 0;
  d->bytes = 0;
}

static int set_buf(struct imgdata_s *data, uint8_t n, imgdata_format_t *f,
                   uint8_t *ptr, uint32_t size)
{
  struct dvp_s *d = (struct dvp_s *)data;
  uintptr_t addr = (uintptr_t)ptr;
  uint32_t bytes;
  irqstate_t flags = enter_critical_section();
  int ret = -EINVAL;

  if (!d->online || d->fault || d->stream_state == STOPPING ||
      d->buf_state == WRITING ||
      (d->stream_state == RUNNING && !d->publishing))
    {
      goto out;
    }

  /* Invalidate any stale arm even when the upper half ignores errors. */
  forget(d);
  if (layout(n, f, &bytes) < 0 || size < bytes || addr > UINT32_MAX - size ||
      !valid_range(addr, size))
    {
      goto out;
    }

  d->target = addr;
  d->bytes = bytes;
  d->buf_state = ARMED;
  ret = 0;
out:
  leave_critical_section(flags);
  return ret;
}

static bool idle(void)
{
  for (unsigned int i = 0; i < IDLE_POLLS; i++)
    {
      if (bk7258_camera_yuv_idle())
        {
          return true;
        }
    }

  return false;
}

/* No second status read in the ISR. Reset removes residual latched events.
 * After timeout, never publish or recycle the target in this open session.
 */

static int drain(struct dvp_s *d)
{
  wr(d, INT_EN, 0);
  up_disable_irq(d->irq);
  wr(d, CTRL, rd(d, CTRL) & ~ENABLE);
  if (d->buf_state == WRITING && !idle())
    {
      /* Mark fault before the fence. Never re-enable the master on
       * timeout. The fence asserts reset and handles the second poll.
       */

      d->fault = true;
      d->stream_state = STOPPING;
      bk7258_camera_fence(d->target, d->bytes);

      /* Reset clears peripheral status. Do not read INT_STATUS twice
       * from the ISR, even on a timeout. */
      bk7258_camera_clear_pending(d->irq);
      return -ETIMEDOUT;
    }

  return 0;
}

static void configure(struct dvp_s *d, const imgdata_format_t *f)
{
  uint32_t x = f->width / 8;
  uint32_t y = f->height / 8;

  /* yuv_buf_hal.c:28-63. Active-high HS/VS, no reversal or encoder. */
  wr(d, CTRL, INPUT_YUYV | EDGE_DETECT | MCLK_DIV6 | SOI_POS);
  wr(d, PIXEL, x | (y << Y_SHIFT) | ((x * y / 2) << BLOCK_SHIFT));
  wr(d, RESIZE, (x << RX_SHIFT) | (y << RY_SHIFT));
  wr(d, INT_MASKS, ERR_MASKS);
}

static int arm_target(struct dvp_s *d)
{
  if (!d->online || d->fault || !gc2145_ready(d->sensor) ||
      d->stream_state != RUNNING || d->buf_state != ARMED ||
      !valid_range(d->target, d->bytes))
    {
      return -EINVAL;
    }

  up_flush_dcache(d->target, d->target + d->bytes);
  wr(d, EM_BASE, (uint32_t)d->target);
  wr(d, EMR_BASE, (uint32_t)d->target);
  if (rd(d, EM_BASE) != d->target || rd(d, EMR_BASE) != d->target)
    {
      return -EIO;
    }

  d->target_generation = d->generation;
  d->buf_state = WRITING;
  bk7258_camera_clear_pending(d->irq);
  wr(d, INT_EN, VSYNC_NEG | YUV_ARV | ERRORS);
  wr(d, CTRL, rd(d, CTRL) | ENABLE);
  up_enable_irq(d->irq);
  return 0;
}

/* Called with normal IRQs excluded. A close after a failed drain is safe
 * only because the platform fence guarantees no remaining master access.
 */

static int halt(struct dvp_s *d)
{
  d->stream_state = STOPPING;
  d->complete = NULL;
  d->arg = NULL;
  d->recovering = false;
  if (d->fault || drain(d) < 0)
    {
      return -ETIMEDOUT;
    }

  if (!d->publishing)
    {
      wr(d, INT_STATUS, rd(d, INT_STATUS));
    }

  reset_yuv(d);
  bk7258_camera_clear_pending(d->irq);
  forget(d);
  d->stream_state = OFF;
  return 0;
}

static int stop(struct imgdata_s *data)
{
  struct dvp_s *d = (struct dvp_s *)data;
  irqstate_t flags = enter_critical_section();
  int ret = d->online ? halt(d) : 0;
  leave_critical_section(flags);
  return ret;
}

static int start(struct imgdata_s *data, uint8_t n, imgdata_format_t *f,
                 imgdata_interval_t *t, imgdata_capture_t cb, void *arg)
{
  struct dvp_s *d = (struct dvp_s *)data;
  irqstate_t flags = enter_critical_section();
  int ret = -EINVAL;
  if (!d->online || d->fault || d->stream_state != OFF || d->publishing)
    {
      ret = -EBUSY;
      goto out;
    }

  if (!cb || d->buf_state != ARMED || !gc2145_ready(d->sensor) ||
      validate(data, n, f, t) < 0)
    {
      forget(d);
      goto out;
    }

  d->generation++;
  d->complete = cb;
  d->arg = arg;
  d->format = *f;
  d->recovering = false;
  reset_yuv(d);
  configure(d, f);
  wr(d, INT_STATUS, rd(d, INT_STATUS));
  d->stream_state = RUNNING;
  ret = arm_target(d);
  if (ret < 0)
    {
      halt(d);
    }

out:
  leave_critical_section(flags);
  return ret;
}

static int bk7258_yuvb_isr(int irq, void *context, void *arg)
{
  struct dvp_s *d = arg;
  (void)context;
  irqstate_t flags = enter_critical_section();
  if (!d->online || irq != d->irq)
    {
      goto out;
    }

  uint32_t status = rd(d, INT_STATUS);
  wr(d, INT_STATUS, status);
  uint32_t gen = d->target_generation;
  if (d->stream_state != RUNNING || d->buf_state != WRITING ||
      gen != d->generation || !d->complete)
    {
      goto out;
    }

  /* An error wins even when EOF and VSYNC are in the same snapshot.
   * Keep only the next falling edge enabled. No VSYNC: STREAMOFF can
   * always drain/reset without depending on the sensor.
   */

  bool bad = d->recovering;
  if (!bad && (status & ERRORS))
    {
      if (drain(d) == 0)
        {
          d->recovering = true;
          wr(d, INT_EN, VSYNC_NEG);
          up_enable_irq(d->irq);
        }

      goto out;
    }

  if (!(status & (bad ? VSYNC_NEG : YUV_ARV)))
    {
      goto out;
    }

  /* T1 denotes the observed EOF interrupt, not the publication time.
   * An error without EOF has no timestamp. */
  d->eof = (struct timeval){0};
  if (!bad && bk7258_camera_gettime(&d->eof) < 0)
    {
      bad = true;
    }

  if (drain(d) < 0)
    {
      goto out;
    }

  d->recovering = false;
  if (bad)
    {
      reset_yuv(d);
      configure(d, &d->format);
    }

  up_invalidate_dcache(d->target, d->target + d->bytes);
  uint32_t used = bad ? 0 : d->bytes;
  imgdata_capture_t cb = d->complete;
  void *cookie = d->arg;
  forget(d);
  d->publishing = true;
  d->published = (struct timeval){0};
  bk7258_camera_gettime(&d->published);
  leave_critical_section(flags);

  /* Single CP IRQ context, source masked. complete_capture may call
   * set_buf or stop synchronously. Never hold a lower-half lock here.
   */
  int ret = cb(bad ? 1 : 0, used, &d->eof, cookie);

  flags = enter_critical_section();
  if (d->generation == gen && d->stream_state == RUNNING)
    {
      if (ret < 0 || d->buf_state != ARMED || arm_target(d) < 0)
        {
          halt(d);
        }
    }

  d->publishing = false;
out:
  leave_critical_section(flags);
  return 0;
}

static int init_data(struct imgdata_s *data)
{
  struct dvp_s *d = (struct dvp_s *)data;
  uintptr_t offset = bk7258_camera_soc_offset();
  int ret = -EINVAL;
  d->irq = bk7258_camera_irq(58);
  if (offset != 0 || d->irq < 0 ||
      d->irq >= NR_IRQS || !gc2145_ready(d->sensor))
    {
      goto fail;
    }

#ifdef CONFIG_ARCH_DCACHE
  if (up_get_dcache_linesize() != LINE)
    {
      goto fail;
    }
#endif

  d->base = YUV_BASE + offset;
  ret = bk7258_camera_yuv_on();
  if (ret < 0)
    {
      goto fail;
    }

  up_disable_irq(d->irq);
  reset_yuv(d);
  wr(d, INT_EN, 0);
  wr(d, INT_STATUS, rd(d, INT_STATUS));
  bk7258_camera_clear_pending(d->irq);
  ret = irq_attach(d->irq, bk7258_yuvb_isr, d);
  if (ret < 0)
    {
      bk7258_camera_yuv_off();
      goto fail;
    }

  forget(d);
  d->stream_state = OFF;
  d->fault = false;
  d->online = true;
  return 0;

fail:
  /* Offline capture_open does not undo sensor init on IMGDATA_INIT error. */
  d->sensor->sensor.ops->uninit(&d->sensor->sensor);
  return ret;
}

static int uninit_data(struct imgdata_s *data)
{
  struct dvp_s *d = (struct dvp_s *)data;
  int ret = stop(data);
  if (d->online)
    {
      d->online = false;
      irq_detach(d->irq);
      bk7258_camera_yuv_off();
    }

  return ret;
}

#ifdef CONFIG_BK7258_CAMERA_MMAP
static void *alloc_buf(struct imgdata_s *data, uint32_t align, uint32_t size)
{
  struct dvp_s *d = (struct dvp_s *)data;
  if (!d->online || d->fault || !size || align > LINE ||
      (align != 0 && (align & (align - 1)) != 0) ||
      size % (640u * 480u * 2u))
    {
      return NULL;
    }

  void *ptr = bk7258_camera_psram_alloc(LINE, size);
  if (ptr && !valid_range((uintptr_t)ptr, size))
    {
      bk7258_camera_psram_free(ptr);
      return NULL;
    }

  return ptr;
}

static void free_buf(struct imgdata_s *data, void *ptr)
{
  struct dvp_s *d = (struct dvp_s *)data;
  if (ptr && d->stream_state == OFF && !d->fault)
    {
      bk7258_camera_psram_free(ptr);
    }

  /* On timeout quarantine the entire MMAP pool until board reset. */
}
#endif

static const struct imgdata_ops_s ops =
{
  .init = init_data,
  .uninit = uninit_data,
  .validate_frame_setting = validate,
  .set_buf = set_buf,
  .start_capture = start,
  .stop_capture = stop,
#ifdef CONFIG_BK7258_CAMERA_MMAP
  .alloc = alloc_buf,
  .free = free_buf,
#endif
};

struct imgdata_s *bk7258_dvp_bind(struct gc2145_s *sensor)
{
  static struct dvp_s dev = { .data = { .ops = &ops } };
  dev.sensor = sensor;
  return &dev.data;
}
