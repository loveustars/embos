/* AI-assisted: offline backend included only by the host build. */
#include <assert.h>
#ifdef NDEBUG
#  error "The host verifier requires active assertions"
#endif

#define HOST_FRAMES 8
#define CONVERT preview_uyvy640x480_to_rgb565_160x160

struct backend
{
  uint8_t *map[NBUF];
  enum { QUEUED, HELD, WRITING, DONE } state[NBUF];
  unsigned int dequeued;
  unsigned int queued;
  unsigned int active;
};

static uint8_t g_pool[NBUF][PREVIEW_BYTES];
static const char *g_ppm;

static void save_ppm(const char *path)
{
  FILE *fp = fopen(path, "wb");
  assert(fp);
  fprintf(fp, "P6\n160 160\n255\n");
  for (unsigned int i = 0; i < PREVIEW_PIXELS; i++)
    {
      unsigned int p = g_pixels[i];
      fputc((p >> 11) * 255 / 31, fp);
      fputc(((p >> 5) & 63) * 255 / 63, fp);
      fputc((p & 31) * 255 / 31, fp);
    }

  assert(fclose(fp) == 0);
}

static unsigned int host_setup(int argc, char **argv)
{
  uint8_t *src = g_pool[0];
  g_pixels[0] = 0xbeef;
  assert(CONVERT(NULL, PREVIEW_BYTES, g_pixels, PREVIEW_PIXELS) == -EINVAL);
  assert(CONVERT(src, PREVIEW_BYTES, NULL, PREVIEW_PIXELS) == -EINVAL);
  assert(CONVERT(src, PREVIEW_BYTES - 1, g_pixels, PREVIEW_PIXELS) == -EINVAL);
  assert(CONVERT(src, PREVIEW_BYTES, g_pixels, PREVIEW_PIXELS - 1) == -EINVAL);
  assert(g_pixels[0] == 0xbeef);

  if (argc == 4)
    {
      /* Python supplies a full packed frame containing the UART samples. */
      FILE *in = fopen(argv[1], "rb");
      assert(in);
      assert(fread(src, 1, PREVIEW_BYTES, in) == PREVIEW_BYTES);
      assert(fgetc(in) == EOF && !ferror(in));
      assert(fclose(in) == 0);
      assert(CONVERT(src, PREVIEW_BYTES, g_pixels, PREVIEW_PIXELS) == 0);
      FILE *out = fopen(argv[2], "wb");
      assert(out);
      assert(fwrite(g_pixels, PREVIEW_PIXELS * sizeof(uint16_t), 1, out) == 1);
      assert(fclose(out) == 0);
      g_ppm = argv[3];
    }
  else if (argc != 1)
    {
      fprintf(stderr, "usage: %s [frame.uyvy result.rgb565 bars.ppm]\n", argv[0]);
      exit(EXIT_FAILURE);
    }

  return HOST_FRAMES + 1;  /* Last PUTAREA raises SIGTERM before this limit. */
}

static int prepare(struct backend *dev)
{
  for (unsigned int i = 0; i < NBUF; i++)
    {
      dev->map[i] = g_pool[i];
    }

  return 0;
}

/* Six 80-pixel bands, a horizontal white stripe and yellow margins. */
static void bars(uint8_t *dst, unsigned int seq)
{
  static const uint8_t yuv[][3] =
    {
      {81, 90, 240}, {145, 54, 34}, {41, 240, 110}, {235, 128, 128},
      {126, 128, 128}, {16, 128, 128}, {210, 16, 146}
    };

  for (unsigned int y = 0; y < PREVIEW_HEIGHT; y++)
    {
      for (unsigned int x = 0; x < PREVIEW_WIDTH; x += 2)
        {
          unsigned int band = x < 80 || x >= 560 ? 6 : (x - 80) / 80;
          if (band < 6 && y >= seq * 48 && y < seq * 48 + 12)
            {
              band = 3;
            }

          const uint8_t *c = yuv[band];
#if UV_SWAP
          dst[0] = c[2];
          dst[2] = c[1];
#else
          dst[0] = c[1];
          dst[2] = c[2];
#endif
          dst[1] = dst[3] = c[0];
          dst += 4;
        }
    }
}

static int dequeue(struct backend *dev, struct frame *f)
{
  unsigned int i = dev->dequeued % NBUF;
  assert(dev->state[i] == QUEUED);
  dev->state[i] = HELD;
  dev->dequeued++;
  dev->active = i;
  bars(dev->map[i], dev->dequeued);
  f->index = i;
  f->bytes = PREVIEW_BYTES;
  f->bad = false;
  f->t1 = now_us();
  f->t2 = now_us();
  return 0;
}

static int putarea(struct backend *dev)
{
  unsigned int i = dev->active;
  unsigned int n = dev->dequeued;
  assert(dev->state[i] == HELD);
  dev->state[i] = WRITING;
  unsigned int stripe = 16 * n * PREVIEW_EDGE;
  assert(g_pixels[stripe - PREVIEW_EDGE] == 0xf800);
  assert(g_pixels[stripe] == 0xffff);
  assert(g_pixels[stripe + 4 * PREVIEW_EDGE] == 0xf800);
  assert(g_pixels[0] == 0xf800 && g_pixels[30] == 0x07e0);
  assert(g_pixels[60] == 0x001f && g_pixels[90] == 0xffff);
  assert(g_pixels[120] == 0x8410 && g_pixels[159] == 0x0000);
  assert(((uint8_t *)g_pixels)[0] == 0 && ((uint8_t *)g_pixels)[1] == 0xf8);
  if (n == HOST_FRAMES)
    {
      assert(raise(SIGTERM) == 0);
      assert(g_stop && dev->state[i] == WRITING);
    }

  int rc = n == 2 ? -EIO : n == 4 ? -ETIMEDOUT : 0;
  dev->state[i] = DONE;
  return rc;
}

static int enqueue(struct backend *dev, unsigned int i)
{
  assert(i == dev->active && dev->state[i] == DONE);
  assert(dev->queued + 1 == dev->dequeued);
  dev->state[i] = QUEUED;
  dev->queued++;
  return 0;
}

static int finish(struct backend *dev)
{
  unsigned int leaked = 0;
  for (unsigned int i = 0; i < NBUF; i++)
    {
      leaked += dev->state[i] != QUEUED;
    }

  printf("QBUF=%u/%u leaked=%u\n", dev->queued, dev->dequeued, leaked);
  assert(leaked == 0 && dev->queued == dev->dequeued);
  return 0;
}

static int host_verify(const struct backend *dev, const struct stats *s)
{
  assert(g_stop && dev->dequeued == HOST_FRAMES);
  assert(s->returned == HOST_FRAMES && s->ok == HOST_FRAMES - 2);
  assert(s->put_errors == 2 && s->failed == 2);
  assert(s->latency[3].sum ==
         s->latency[0].sum + s->latency[1].sum + s->latency[2].sum);
  for (unsigned int i = 0; i < 4; i++)
    {
      const struct interval *a = &s->latency[i];
      assert(a->min <= a->sum / s->ok && a->sum / s->ok <= a->max);
    }

  if (g_ppm)
    {
      save_ppm(g_ppm);
    }

  puts("PASS guards, RGB565-LE, EIO, ETIMEDOUT, SIGTERM");
  return EXIT_SUCCESS;
}
