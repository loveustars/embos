// AI-assisted: 无硬件的传感器及 YUV_BUF 状态机回归，待人工校验
/* Native test only. Link the register array into an ordinary user-space
 * memory section at the documented MMIO address. Never run on a board. */
#include <nuttx/config.h>
#include <nuttx/arch.h>
#include <nuttx/cache.h>
#include <nuttx/irq.h>
#include <nuttx/spinlock.h>
#include <stdio.h>
#include <errno.h>
#define BK7258_CAMERA_CUSTOM_TIME
#include "bk7258_camera_plat.h"

#define CHECK(x) do { if (!(x)) { printf("FAIL %d %s\n", __LINE__, #x); \
                                  __builtin_trap(); } } while (0)
#define BYTES (640u * 480 * 2)
static volatile uint32_t regs[64] __attribute__((section(".mockregs")));
static uint8_t buffers[2][BYTES] __attribute__((aligned(32)));
static unsigned int depth, flushes, invalidates, calls, errors, fenced;
static int action;
static bool busy, masked;
static irqstate_t lock_test(void) { return depth++; }
static void unlock_test(irqstate_t f) { CHECK(depth == f + 1); depth--; }
static void cache_test(uintptr_t a, uintptr_t b, unsigned int *counter)
{
  CHECK(b - a == BYTES && !(a & 31));
  ++*counter;
}

#undef enter_critical_section
#undef leave_critical_section
#undef up_flush_dcache
#undef up_invalidate_dcache
#undef up_disable_irq
#undef up_enable_irq
#undef irq_attach
#undef irq_detach
#define enter_critical_section() lock_test()
#define leave_critical_section(f) unlock_test(f)
#define up_flush_dcache(a,b) cache_test(a,b,&flushes)
#define up_invalidate_dcache(a,b) cache_test(a,b,&invalidates)
#define up_disable_irq(i) ((void)(i), masked = true)
#define up_enable_irq(i) ((void)(i), masked = false)
#define irq_attach(i,h,p) ((void)(i),(void)(h),(void)(p),0)
#define irq_detach(i) ((void)(i))

#include "bk7258_dvp.c"

uintptr_t bk7258_camera_soc_offset(void) { return 0; }
int bk7258_camera_irq(unsigned int source) { CHECK(source == 58); return 1; }
int bk7258_camera_yuv_on(void) { return 0; }
void bk7258_camera_yuv_off(void) {}
bool bk7258_camera_yuv_idle(void) { return !busy; }
void bk7258_camera_fence(uintptr_t p, size_t n)
{
  CHECK(p == (uintptr_t)buffers[0] && n == BYTES);
  fenced++;
}
void bk7258_camera_clear_pending(int irq) { CHECK(irq == 1); }
int bk7258_camera_gettime(struct timeval *t)
{
  static unsigned int tick;
  t->tv_usec = ++tick;
  return 0;
}

bool bk7258_camera_addr_is_dma_valid(uintptr_t addr, size_t bytes)
{
  return (addr == (uintptr_t)buffers[0] || addr == (uintptr_t)buffers[1])
         && bytes == BYTES;
}

void *bk7258_camera_psram_alloc(size_t alignment, size_t bytes)
{
  CHECK(alignment == 32 && bytes == BYTES);
  return buffers[0];
}

void bk7258_camera_psram_free(void *p) { CHECK(p == buffers[0]); }

static imgdata_format_t fmt = {640, 480, IMGDATA_PIX_FMT_UYVY};
static imgdata_interval_t period = {1, 20};

static int done(uint8_t result, uint32_t bytes, const struct timeval *t,
                void *arg)
{
  struct dvp_s *d = arg;
  CHECK(!depth && masked && !(regs[CTRL / 4] & ENABLE));
  CHECK(invalidates == ++calls);
  CHECK(bytes == (result ? 0 : BYTES));
  CHECK(result || (t->tv_usec && t->tv_usec < d->published.tv_usec));
  errors += !!result;
  if (action == 1)
    {
      CHECK(set_buf(&d->data, 1, &fmt, buffers[1], BYTES) == 0);
    }
  else if (action == 2)
    {
      CHECK(stop(&d->data) == 0);
    }
  else if (action == 3)
    {
      CHECK(set_buf(&d->data, 1, &fmt, buffers[1] + 1, BYTES) == -EINVAL);
    }

  return 0;
}

static void inject(struct dvp_s *d, uint32_t bits)
{
  regs[INT_STATUS / 4] = bits;
  bk7258_yuvb_isr(1, NULL, d);
  CHECK(!depth);
  regs[INT_STATUS / 4] = 0; /* model W1C */
}

static void begin(struct dvp_s *d)
{
  CHECK(set_buf(&d->data, 1, &fmt, buffers[0], BYTES) == 0);
  CHECK(start(&d->data, 1, &fmt, &period, done, d) == 0);
  CHECK(d->buf_state == WRITING && !masked);
  CHECK(regs[GLOBAL / 4] == 0x00000003u);
  CHECK(regs[CTRL / 4] == 0x00080601u);
  CHECK(regs[EM_BASE / 4] == (uintptr_t)buffers[0]);
  CHECK(regs[EMR_BASE / 4] == (uintptr_t)buffers[0]);
  CHECK(regs[PIXEL / 4] == 0x09603c50u);
  CHECK(regs[INT_MASKS / 4] == 0x3cu && regs[RESIZE / 4] == 0x78a0u);
}

static unsigned int transfers, off_count, fail_at;
static bool wrong_id, partial;
static uint8_t page, values[256];

static int fake_xfer(struct i2c_master_s *bus, struct i2c_msg_s *m, int n)
{
  (void)bus;
  CHECK(m->frequency == 100000 && m->addr == 0x3c);
  if (++transfers == fail_at)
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
                       reg == 0xf1 ? (wrong_id ? 0 : 0x45) : values[reg];
      return partial ? 1 : 2;
    }

  CHECK(n == 1 && m->length == 2);
  if (reg == 0xfe)
    {
      page = m->buffer[1];
    }
  else if (!page)
    {
      values[reg] = m->buffer[1];
    }

  return 0;
}

static int on(struct i2c_master_s **bus)
{
  static const struct i2c_ops_s iops = { .transfer = fake_xfer };
  static struct i2c_master_s master = { .ops = &iops };
  *bus = &master;
  return 0;
}

static void off(void) { off_count++; }

int main(void)
{
  struct gc2145_s gc;
  struct imgsensor_s *s = &gc.sensor;
  CHECK(gc2145_bind(&gc, on, off) == 0);
  fail_at = 1;
  CHECK(!s->ops->is_available(s) && transfers == 1);
  fail_at = 3;
  CHECK(!s->ops->is_available(s) && transfers == 3);
  wrong_id = true;
  CHECK(!s->ops->is_available(s));
  wrong_id = false;
  partial = true;
  CHECK(!s->ops->is_available(s));
  partial = false;
  CHECK(s->ops->is_available(s) && off_count == 5);
  fail_at = transfers + 4;
  CHECK(s->ops->init(s) < 0 && !gc.ready && off_count == 6);
  CHECK(s->ops->init(s) == 0 && gc.ready);
  CHECK(values[0x84] == 0x02);
  CHECK(s->fmtdescs[0].pixelformat == V4L2_PIX_FMT_UYVY);
  CHECK(s->frmsizes[0].pixel_format == V4L2_PIX_FMT_UYVY);
  CHECK(s->frmintervals[0].pixel_format == V4L2_PIX_FMT_UYVY);
  imgsensor_interval_t actual = {0};
  CHECK(s->ops->get_frame_interval != NULL);
  CHECK(s->ops->get_frame_interval(s, IMGSENSOR_STREAM_TYPE_VIDEO,
                                   &actual) == 0);
  CHECK(actual.numerator == 1 && actual.denominator == CONFIG_VIDEO_GC2145_FPS);
  CHECK(s->ops->get_frame_interval(s, IMGSENSOR_STREAM_TYPE_STILL,
                                   &actual) == -EINVAL);
  CHECK(s->ops->get_frame_interval(s, IMGSENSOR_STREAM_TYPE_VIDEO,
                                   NULL) == -EINVAL);
  puts("PASS get_frame_interval VIDEO 1/20, reject STILL and NULL");
  imgsensor_format_t sf = {640, 480, IMGSENSOR_PIX_FMT_UYVY};
  imgsensor_interval_t si = {1, 20};
  CHECK(s->ops->validate_frame_setting(s, 0, 1, &sf, &si) == 0);
  CHECK(s->ops->validate_frame_setting(s, 1, 1, &sf, &si) == -EINVAL);
  sf.pixelformat = IMGSENSOR_PIX_FMT_YUYV;
  CHECK(s->ops->validate_frame_setting(s, 0, 1, &sf, &si) == -EINVAL);
  sf.pixelformat = IMGSENSOR_PIX_FMT_UYVY;
  si.denominator = 30;
  CHECK(s->ops->validate_frame_setting(s, 0, 1, &sf, &si) == -EINVAL);
  puts("PASS sensor ID, ACK, short transfer, rollback, VGA readback, mode");
  struct imgdata_s *data = bk7258_dvp_bind(&gc);
  struct dvp_s *d = (struct dvp_s *)data;
  CHECK((uintptr_t)regs == YUV_BASE && init_data(data) == 0);
  CHECK(regs[GLOBAL / 4] == 3u);
  CHECK(validate(data, 1, &fmt, &period) == 0);
  fmt.pixelformat = IMGDATA_PIX_FMT_YUYV;
  CHECK(validate(data, 1, &fmt, &period) == -EINVAL);
  CHECK(set_buf(data, 1, &fmt, buffers[0], BYTES) == -EINVAL);
  fmt.pixelformat = IMGDATA_PIX_FMT_UYVY;
  puts("PASS UYVY enumeration and validation, reject YUYV, GC2145 0x84=0x02");
  const uint32_t alignments[] = {0, 4, 16, 32};
  for (size_t i = 0; i < sizeof(alignments) / sizeof(alignments[0]); i++)
    {
      CHECK(data->ops->alloc(data, alignments[i], BYTES) == buffers[0]);
      data->ops->free(data, buffers[0]);
    }

  CHECK(data->ops->alloc(data, 3, BYTES) == NULL);
  CHECK(data->ops->alloc(data, 64, BYTES) == NULL);
  puts("PASS alloc 0/4/16/32 use 32-byte PSRAM alignment, reject 3/64");
  CHECK(set_buf(data, 1, &fmt, buffers[0], BYTES) == 0);
  CHECK(set_buf(data, 1, &fmt, buffers[0], BYTES - 1) == -EINVAL);
  CHECK(start(data, 1, &fmt, &period, done, d) == -EINVAL);
  CHECK(set_buf(data, 1, &fmt, buffers[0] + 1, BYTES) == -EINVAL);
  CHECK(set_buf(data, 1, &fmt, (void *)0xffffffe0u, BYTES) == -EINVAL);
  CHECK(set_buf(data, 1, &fmt, (void *)0x1000u, BYTES) == -EINVAL);
  CHECK(set_buf(data, 1, &fmt, NULL, BYTES) == -EINVAL);
  fmt.width = 2048;
  CHECK(validate(data, 1, &fmt, &period) == -EINVAL);
  fmt.width = 640;
  CHECK(!regs[EM_BASE / 4] && !regs[EMR_BASE / 4]);
  puts("PASS capacity, alignment, overflow, reachability, stale arm");
  begin(d);
  action = 1;
  inject(d, YUV_ARV);
  CHECK(calls == 1 && flushes == 2 && d->target == (uintptr_t)buffers[1]);
  inject(d, FIFO_FULL | VSYNC_NEG | YUV_ARV);
  CHECK(calls == 1 && d->recovering && !(regs[CTRL / 4] & ENABLE));
  inject(d, VSYNC_NEG);
  CHECK(calls == 2 && errors == 1 && !d->recovering);
  CHECK(regs[CTRL / 4] == 0x00080601u && regs[GLOBAL / 4] == 3u);
  action = 2;
  inject(d, YUV_ARV);
  CHECK(d->stream_state == OFF && masked);
  CHECK(regs[CTRL / 4] == 0x00080600u && regs[GLOBAL / 4] == 3u);
  puts("PASS GLOBAL=3, CTRL on=0x00080601 off=0x00080600, PIXEL/MASKS/RESIZE");
  inject(d, YUV_ARV);
  CHECK(calls == 3);
  uint32_t gen = d->generation;
  begin(d);
  CHECK(d->generation == gen + 1);
  d->target_generation = gen;
  inject(d, YUV_ARV);
  CHECK(calls == 3);
  d->target_generation = d->generation;
  action = 0;
  inject(d, YUV_ARV);
  CHECK(d->stream_state == OFF && calls == 4);
  begin(d);
  action = 3;
  inject(d, YUV_ARV);
  CHECK(d->stream_state == OFF && calls == 5);
  CHECK(uninit_data(data) == 0 && s->ops->uninit(s) == 0);
  CHECK(s->ops->init(s) == 0 && init_data(data) == 0);
  puts("PASS rearm, coalesced error, VSYNC reset, nested stop, late IRQ, restart");
  begin(d);
  busy = true;
  CHECK(stop(data) == -ETIMEDOUT && fenced == 1 && masked);
  CHECK(set_buf(data, 1, &fmt, buffers[0], BYTES) == -EINVAL);
  inject(d, YUV_ARV);
  CHECK(calls == 5);
  puts("PASS bounded timeout, fence, quarantine");
  return 0;
}
