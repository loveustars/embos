/* AI-assisted: BK7258 FIFO camera -> blocking GC9D01 preview. */
#ifdef __NuttX__
#  include <nuttx/config.h>
#  include <nuttx/lcd/lcd_dev.h>
#  include <nuttx/video/fb.h>
#  include <sys/ioctl.h>
#  include <sys/mman.h>
#  include <sys/videoio.h>
#  include <fcntl.h>
#  include <poll.h>
#  include <unistd.h>
#endif

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "uyvy_to_rgb565.h"

#define NBUF 2

struct frame
{
  unsigned int index;
  size_t bytes;
  bool bad;
  int64_t t1;
  int64_t t2;
};

struct interval
{
  uint64_t min;
  uint64_t sum;
  uint64_t max;
};

struct stats
{
  unsigned int ok;
  unsigned int failed;
  unsigned int put_errors;
  unsigned int returned;
  struct interval latency[4];
};

static volatile sig_atomic_t g_stop;
static uint16_t *g_pixels; /* Heap-allocated 50 KiB buffer, freed on exit. */

static void stop_preview(int signo)
{
  (void)signo;
  g_stop = 1;
}

#ifdef __NuttX__
static int64_t timeval_us(const struct timeval *tv)
{
  if ((uint64_t)tv->tv_sec > (INT64_MAX - 999999) / 1000000 ||
      (uint64_t)tv->tv_usec >= 1000000)
    {
      return -1;
    }

  return (int64_t)tv->tv_sec * 1000000 + tv->tv_usec;
}
#endif

static int64_t now_us(void)
{
#if defined(__NuttX__) && defined(CONFIG_BK7258_CAMERA_CUSTOM_TIME)
  extern int bk7258_camera_gettime(struct timeval *tv);
  struct timeval tv;
  return bk7258_camera_gettime(&tv) < 0 ? -1 : timeval_us(&tv);
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0)
    {
      return -1;
    }

  return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
#endif
}

#ifdef __NuttX__
#define CAPTURE V4L2_BUF_TYPE_VIDEO_CAPTURE

struct backend
{
  int video;
  int lcd;
  bool running;
  uint8_t *map[NBUF];
};

static int control(int fd, int request, void *arg)
{
  int rc;
  do
    {
      rc = ioctl(fd, request, (unsigned long)(uintptr_t)arg);
    }
  while (rc < 0 && errno == EINTR);

  return rc < 0 ? -errno : 0;
}

static int enqueue(struct backend *dev, unsigned int index)
{
  struct v4l2_buffer b =
    {
      .type = CAPTURE, .memory = V4L2_MEMORY_MMAP,
      .index = index, .length = PREVIEW_BYTES
    };

  return control(dev->video, VIDIOC_QBUF, &b);
}

static int prepare(struct backend *dev)
{
  struct fb_videoinfo_s info = {0};
  struct v4l2_format fmt = { .type = CAPTURE };
  struct v4l2_pix_format *p = &fmt.fmt.pix;
  struct v4l2_requestbuffers req =
    {
      .type = CAPTURE, .memory = V4L2_MEMORY_MMAP,
      .mode = V4L2_BUF_MODE_FIFO, .count = NBUF
    };
  enum v4l2_buf_type type = CAPTURE;
  int rc;

  dev->video = -1;
  dev->lcd = open("/dev/lcd0", O_RDWR);
  if (dev->lcd < 0)
    {
      return -errno;
    }

  rc = control(dev->lcd, LCDDEVIO_GETVIDEOINFO, &info);
  if (rc < 0)
    {
      return rc;
    }

  if (info.xres != PREVIEW_EDGE || info.yres != PREVIEW_EDGE ||
      info.fmt != FB_FMT_RGB16_565 || info.nplanes != 1)
    {
      return -EINVAL;
    }

  if (ioctl(dev->lcd, LCDDEVIO_SETPOWER, (unsigned long)CONFIG_LCD_MAXPOWER) < 0)
    {
      return -errno;
    }

  dev->video = open("/dev/video0", O_RDWR | O_NONBLOCK);
  if (dev->video < 0)
    {
      return -errno;
    }

  p->width = PREVIEW_WIDTH;
  p->height = PREVIEW_HEIGHT;
  p->pixelformat = V4L2_PIX_FMT_UYVY;
  p->field = V4L2_FIELD_ANY;
  rc = control(dev->video, VIDIOC_S_FMT, &fmt);
  if (rc < 0)
    {
      return rc;
    }

  if (p->width != PREVIEW_WIDTH || p->height != PREVIEW_HEIGHT ||
      p->pixelformat != V4L2_PIX_FMT_UYVY ||
      (p->bytesperline && p->bytesperline != PREVIEW_WIDTH * 2) ||
      (p->sizeimage && p->sizeimage != PREVIEW_BYTES))
    {
      return -EINVAL;
    }

  rc = control(dev->video, VIDIOC_REQBUFS, &req);
  if (rc < 0)
    {
      return rc;
    }

  if (req.count != NBUF || req.mode != V4L2_BUF_MODE_FIFO ||
      req.memory != V4L2_MEMORY_MMAP)
    {
      return -EINVAL;
    }

  for (unsigned int i = 0; i < NBUF; i++)
    {
      struct v4l2_buffer b =
        {
          .type = CAPTURE, .memory = V4L2_MEMORY_MMAP, .index = i
        };

      rc = control(dev->video, VIDIOC_QUERYBUF, &b);
      if (rc < 0)
        {
          return rc;
        }

      if (b.length != PREVIEW_BYTES || b.index != i)
        {
          return -EINVAL;
        }

      void *addr = mmap(NULL, b.length, PROT_READ | PROT_WRITE,
                        MAP_SHARED, dev->video, b.m.offset);
      if (addr == MAP_FAILED)
        {
          return -errno;
        }

      dev->map[i] = addr;
    }

  for (unsigned int i = 0; i < NBUF; i++)
    {
      rc = enqueue(dev, i);
      if (rc < 0)
        {
          return rc;
        }
    }

  rc = control(dev->video, VIDIOC_STREAMON, &type);
  dev->running = rc == 0;
  return rc;
}

static int dequeue(struct backend *dev, struct frame *f)
{
  struct pollfd pfd = { .fd = dev->video, .events = POLLIN };
  int64_t start = now_us();

  while (!g_stop)
    {
      struct v4l2_buffer b = { .type = CAPTURE, .memory = V4L2_MEMORY_MMAP };
      int64_t now = now_us();
      if (start < 0 || now < start)
        {
          return -EIO;
        }

      if (now - start >= 2000000)
        {
          return -ETIMEDOUT;
        }

      int rc = poll(&pfd, 1, 100);
      if (rc == 0 || (rc < 0 && errno == EINTR))
        {
          continue;
        }

      if (rc < 0)
        {
          return -errno;
        }

      if (!(pfd.revents & POLLIN) ||
          (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)))
        {
          return -EIO;
        }

      if (ioctl(dev->video, VIDIOC_DQBUF, (unsigned long)(uintptr_t)&b) < 0)
        {
          if (errno == EAGAIN || errno == EINTR)
            {
              continue;
            }

          return -errno;
        }

      f->t2 = now_us();
      f->t1 = timeval_us(&b.timestamp);
      f->index = b.index;
      f->bytes = b.bytesused;
      f->bad = b.type != CAPTURE || b.memory != V4L2_MEMORY_MMAP ||
               b.length != PREVIEW_BYTES || (b.flags & V4L2_BUF_FLAG_ERROR);
      return 0;
    }

  return -EINTR;
}

static int putarea(struct backend *dev)
{
  struct lcddev_area_s area =
    {
      .row_start = 0, .row_end = PREVIEW_EDGE - 1,
      .col_start = 0, .col_end = PREVIEW_EDGE - 1,
      .stride = PREVIEW_EDGE * sizeof(uint16_t), .data = (uint8_t *)g_pixels
    };

  /* Exactly one synchronous transfer, including on an interrupted write. */
  return ioctl(dev->lcd, LCDDEVIO_PUTAREA, (unsigned long)(uintptr_t)&area)
         < 0 ? -errno : 0;
}

static int finish(struct backend *dev)
{
  enum v4l2_buf_type type = CAPTURE;
  int rc = dev->running ? control(dev->video, VIDIOC_STREAMOFF, &type) : 0;

  for (unsigned int i = 0; i < NBUF; i++)
    {
      /* openVela capture_mmap can return a direct heap alias without
       * an mm_map entry (EINVAL). Last close frees that backing heap.
       */
      if (dev->map[i] && munmap(dev->map[i], PREVIEW_BYTES) < 0 &&
          errno != EINVAL && !rc)
        {
          rc = -errno;
        }
    }

  if (dev->video >= 0 && close(dev->video) < 0 && !rc)
    {
      rc = -errno;
    }

  if (dev->lcd >= 0 && close(dev->lcd) < 0 && !rc)
    {
      rc = -errno;
    }

  return rc;
}
#else
#  include "tests/host_backend.h"
#endif

/* The CP libc may lack long long printf support. */
static void print_us(uint64_t us)
{
  char digits[21];
  char *end = &digits[20];
  *end = '\0';
  do
    {
      *--end = '0' + us % 10;
      us /= 10;
    }
  while (us);
  printf("%s", end);
}

static void record(struct interval *s, uint64_t us, bool first)
{
  if (first || us < s->min)
    {
      s->min = us;
    }

  if (us > s->max)
    {
      s->max = us;
    }

  s->sum += us;
}

/* Keep all paths from a successful DQBUF to QBUF in this function.
 * Only successful, time-ordered refreshes contribute latency samples.
 */
static int process_frame(struct backend *dev, struct stats *s,
                         const struct frame *f)
{
  int64_t t3 = -1;
  int64_t t4 = -1;
  int rc = -EINVAL;

  if (f->index >= NBUF)
    {
      /* A corrupt index cannot safely be queued. Force STREAMOFF + close. */
      s->failed++;
      return -EIO;
    }

  if (!f->bad && f->bytes == PREVIEW_BYTES)
    {
      rc = preview_uyvy640x480_to_rgb565_160x160(dev->map[f->index],
                                                f->bytes, g_pixels,
                                                PREVIEW_PIXELS);
      t3 = now_us();
      if (!rc)
        {
          rc = putarea(dev);
          t4 = now_us();
          if (rc < 0)
            {
              s->put_errors++;
            }
        }
    }

  int q = enqueue(dev, f->index);
  if (q < 0)
    {
      s->failed++;
      return q;  /* Stop the stream if ownership could not be restored. */
    }

  s->returned++;
#ifdef CONFIG_EXAMPLES_BK_PREVIEW_TRACE
  /* On error T4 marks only the ioctl return, never a completed refresh. */
  const int64_t times[] = {f->t1, f->t2, t3, t4};
  printf("frame=%u index=%u rc=%d", s->returned, f->index, rc);
  for (unsigned int i = 0; i < 4; i++)
    {
      printf(" T%u_us=", i + 1);
      if (times[i] < 0)
        {
          printf("N/A");
        }
      else
        {
          print_us(times[i]);
        }
    }

  putchar('\n');
#endif

  if (rc < 0 || f->t1 <= 0 || f->t1 > f->t2 || f->t2 > t3 || t3 > t4)
    {
      s->failed++;
      printf("frame=%u status=%d\n", s->returned, rc < 0 ? rc : -ERANGE);
      return 0;
    }

  record(&s->latency[0], f->t2 - f->t1, !s->ok);
  record(&s->latency[1], t3 - f->t2, !s->ok);
  record(&s->latency[2], t4 - t3, !s->ok);
  record(&s->latency[3], t4 - f->t1, !s->ok);
  s->ok++;
  return 0;
}

static void summary(const struct stats *s)
{
  static const char *const names[] = {"T1->T2", "T2->T3", "T3->T4", "T1->T4"};
  printf("ok=%u failed=%u put_errors=%u returned=%u\n",
         s->ok, s->failed, s->put_errors, s->returned);
  for (unsigned int i = 0; i < 4; i++)
    {
      const struct interval *a = &s->latency[i];
      printf("%s us min/avg/max=", names[i]);
      if (!s->ok)
        {
          puts("N/A");
          continue;
        }

      print_us(a->min);
      putchar('/');
      print_us(a->sum / s->ok);
      putchar('/');
      print_us(a->max);
      putchar('\n');
    }
}

int main(int argc, char **argv)
{
  struct backend dev = {0};
  struct stats s = {0};
  struct sigaction action = {0};
  struct sigaction old_int;
  struct sigaction old_term;
  unsigned int count;

  int status = EXIT_FAILURE;

  g_pixels = malloc(PREVIEW_PIXELS * sizeof(uint16_t));
  if (!g_pixels)
    {
      puts("preview status=-12");
      return EXIT_FAILURE;
    }

#ifdef __NuttX__
  count = 100;
  if (argc > 1)
    {
      char *end;
      errno = 0;
      unsigned long n = strtoul(argv[1], &end, 10);
      if (argc != 2 || argv[1][0] < '0' || argv[1][0] > '9' ||
          errno || *end || !n || n > UINT_MAX)
        {
          puts("usage: bk_preview [frames]");
          goto out_free;
        }

      count = n;
    }
#else
  count = host_setup(argc, argv);
#endif

  g_stop = 0;
  action.sa_handler = stop_preview;
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGINT, &action, &old_int) < 0)
    {
      goto out_free;
    }

  if (sigaction(SIGTERM, &action, &old_term) < 0)
    {
      sigaction(SIGINT, &old_int, NULL);
      goto out_free;
    }

  int rc = prepare(&dev);
  for (unsigned int n = 0; !rc && !g_stop && n < count; n++)
    {
      struct frame f;
      rc = dequeue(&dev, &f);
      if (rc < 0)
        {
          if (rc == -EINTR && g_stop)
            {
              rc = 0;
            }
          else
            {
              s.failed++;
            }

          break;
        }

      rc = process_frame(&dev, &s, &f);
    }

  int cleanup = finish(&dev);
  sigaction(SIGTERM, &old_term, NULL);
  sigaction(SIGINT, &old_int, NULL);
  summary(&s);
  if (rc < 0 || cleanup < 0)
    {
      printf("preview status=%d cleanup=%d\n", rc, cleanup);
      goto out_free;
    }

#ifdef __NuttX__
  status = s.failed ? EXIT_FAILURE : EXIT_SUCCESS;
#else
  status = host_verify(&dev, &s);
#endif

out_free:
  free(g_pixels);
  g_pixels = NULL;
  return status;
}
