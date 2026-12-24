// AI-assisted: P2 最小 V4L2 采集，可选 CP 同源时钟
/* FIFO capture tests for the openVela video capture interface. */

#include <nuttx/config.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/videoio.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define CAPTURE V4L2_BUF_TYPE_VIDEO_CAPTURE
#define MAX_BUFS 4
#define GUARD 64
#define CANARY 0xa5

struct options
{
  const char *path;
  unsigned int width;
  unsigned int height;
  unsigned int format;
  unsigned int memory;
  unsigned int count;
  unsigned int nbufs;
  unsigned int timeout;
  unsigned int fps;
  bool fps_explicit;
  bool quiet;
  unsigned int bytes;
};

struct slot
{
  uint8_t *data;
  bool queued;
  uint32_t hash;
};

struct camera
{
  const struct options *opt;
  int fd;
  bool running;
  struct slot slots[MAX_BUFS];
};

static int failure(const char *what)
{
  int err = errno;
  printf("%s errno=%d\n", what, err);
  return -1;
}

static int64_t now_us(void)
{
#ifdef CONFIG_BK7258_CAMERA_CUSTOM_TIME
  extern int bk7258_camera_gettime(struct timeval *tv);
  struct timeval tv;

  if (bk7258_camera_gettime(&tv) < 0)
    {
      return failure("bk7258_camera_gettime");
    }

  return (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
#else
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0)
    {
      return failure("clock_gettime");
    }

  return (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
#endif
}

/* Print fixed point without requiring floating point printf. */

static void decimal(uint64_t milli)
{
  printf("%lu.%03u", (unsigned long)(milli / 1000),
         (unsigned int)(milli % 1000));
}

/* The ARM configuration may disable CONFIG_LIBC_LONG_LONG. */

static void print_time(int64_t us)
{
  if (us < 0)
    {
      printf("invalid");
    }
  else if (us < 1000000)
    {
      printf("%u", (unsigned)us);
    }
  else
    {
      printf("%lu%06u", (unsigned long)(us / 1000000),
             (unsigned)(us % 1000000));
    }
}

static int64_t eof_us(const struct v4l2_buffer *b)
{
  const struct timeval *t = &b->timestamp;
  if ((uint64_t)t->tv_sec > (INT64_MAX - 999999) / 1000000 ||
      (uint64_t)t->tv_usec >= 1000000)
    {
      return -1;
    }

  return (int64_t)t->tv_sec * 1000000 + t->tv_usec;
}

static int parse(int argc, char **argv, struct options *o)
{
  int i;
  for (i = 2; i < argc; i++)
    {
      const char *key = argv[i];
      if (!strcmp(key, "-q"))
        {
          o->quiet = true;
          continue;
        }

      if (key[0] != '-' || !key[1] || key[2] || i + 1 >= argc)
        {
          return -1;
        }

      const char *s = argv[++i];
      if (!*s || *s == '-')
        {
          return -1;
        }

      if (key[1] == 'd')
        {
          o->path = s;
        }
      else if (key[1] == 'f')
        {
          if (!strcmp(s, "yuyv"))
            {
              o->format = V4L2_PIX_FMT_YUYV;
            }
          else if (!strcmp(s, "uyvy"))
            {
              o->format = V4L2_PIX_FMT_UYVY;
            }
          else if (!strcmp(s, "rgb565"))
            {
              o->format = V4L2_PIX_FMT_RGB565;
            }
          else
            {
              return -1;
            }
        }
      else if (key[1] == 'm')
        {
          if (!strcmp(s, "mmap"))
            {
              o->memory = V4L2_MEMORY_MMAP;
            }
          else if (!strcmp(s, "userptr"))
            {
              o->memory = V4L2_MEMORY_USERPTR;
            }
          else
            {
              return -1;
            }
        }
      else
        {
          char *end;
          unsigned long n;
          errno = 0;
          n = strtoul(s, &end, 10);
          if (errno || *s < '0' || *s > '9' || *end || !n || n > INT_MAX)
            {
              return -1;
            }

          switch (key[1])
            {
              case 'w': o->width = n; break;
              case 'h': o->height = n; break;
              case 'b': o->nbufs = n; break;
              case 'c': o->count = n; break;
              case 't': o->timeout = n; break;
              case 'r':
                if (n > 120)
                  {
                    return -1;
                  }

                o->fps = n;
                o->fps_explicit = true;
                break;
              default: return -1;
            }
        }
    }

  if (o->nbufs > MAX_BUFS || o->width > UINT16_MAX ||
      o->height > UINT16_MAX ||
      ((o->format == V4L2_PIX_FMT_YUYV ||
        o->format == V4L2_PIX_FMT_UYVY) && (o->width & 1)) ||
      (uint64_t)o->width * o->height * 2 > (INT_MAX - GUARD - 32) / o->nbufs)
    {
      return -1;
    }

  o->bytes = o->width * o->height * 2;
  return 0;
}

static int guard(const struct camera *cam, unsigned int i)
{
  const struct options *o = cam->opt;
  if (o->memory == V4L2_MEMORY_USERPTR)
    {
      const volatile uint8_t *p = cam->slots[i].data + o->bytes;
      for (unsigned int j = 0; j < GUARD; j++)
        {
          if (p[j] != CANARY)
            {
              printf("guard damaged index=%u offset=%u\n", i, j);
              return -1;
            }
        }
    }

  return 0;
}

static int finish(struct camera *cam)
{
  enum v4l2_buf_type type = CAPTURE;
  const struct options *o = cam->opt;
  int ret = 0;

  if (cam->running && ioctl(cam->fd, VIDIOC_STREAMOFF, (uintptr_t)&type) < 0)
    {
      ret = failure("STREAMOFF");
    }

  /* Last close releases the FIFO and MMAP heap in this capture driver.
   * Keep USERPTR storage alive until after close, even on startup failure.
   */

  if (o->memory == V4L2_MEMORY_MMAP)
    {
      for (unsigned int i = 0; i < o->nbufs; i++)
        {
          /* capture_mmap returns a direct heap alias without an mm_map
           * entry. This tree reports EINVAL for such aliases. Last close
           * frees the backing heap. Also handle registered mappings.
           */

          if (cam->slots[i].data &&
              munmap(cam->slots[i].data, o->bytes) < 0 && errno != EINVAL)
            {
              ret = failure("munmap");
            }
        }
    }

  if (cam->fd >= 0 && close(cam->fd) < 0)
    {
      ret = failure("close");
    }

  if (o->memory == V4L2_MEMORY_USERPTR)
    {
      for (unsigned int i = 0; i < o->nbufs; i++)
        {
          if (cam->slots[i].data)
            {
              if (guard(cam, i) < 0)
                {
                  ret = -1;
                }

              free(cam->slots[i].data);
            }
        }
    }

  return ret;
}

static int prepare(struct camera *cam)
{
  const struct options *o = cam->opt;
  struct v4l2_capability cap = {0};
  struct v4l2_format fmt = { .type = CAPTURE };
  struct v4l2_pix_format *p = &fmt.fmt.pix;
  struct v4l2_requestbuffers req =
    {
      .type = CAPTURE, .count = o->nbufs, .memory = o->memory,
      .mode = V4L2_BUF_MODE_FIFO
    };

  cam->fd = open(o->path, O_RDWR | O_NONBLOCK);
  if (cam->fd < 0)
    {
      return failure("open");
    }

  if (ioctl(cam->fd, VIDIOC_QUERYCAP, (uintptr_t)&cap) < 0)
    {
      return failure("QUERYCAP");
    }

  if (!o->quiet)
    {
      printf("driver=%.16s caps=0x%lx\n", (char *)cap.driver,
             (unsigned long)cap.capabilities);
    }
  if (!(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE) ||
      !(cap.capabilities & V4L2_CAP_STREAMING))
    {
      puts("streaming capture unavailable");
      return -1;
    }

  p->width = o->width;
  p->height = o->height;
  p->pixelformat = o->format;
  p->field = V4L2_FIELD_ANY;
  if (ioctl(cam->fd, VIDIOC_S_FMT, (uintptr_t)&fmt) < 0)
    {
      return failure("S_FMT");
    }

  if (p->width != o->width || p->height != o->height ||
      p->pixelformat != o->format ||
      (p->bytesperline && p->bytesperline != o->width * 2) ||
      (p->sizeimage && p->sizeimage != o->bytes))
    {
      puts("S_FMT changed requested packed layout");
      return -1;
    }

  /* Offline capture_s_parm validates the current format. Select the
   * requested layout first. capture_try_fmt uses the
   * initial interval, supplied by GC2145's first frmintervals entry.
   */

  struct v4l2_streamparm parm = { .type = CAPTURE };
  parm.parm.capture.timeperframe.numerator = 1;
  parm.parm.capture.timeperframe.denominator = o->fps;
  int rc = ioctl(cam->fd, VIDIOC_S_PARM, (uintptr_t)&parm);
  if (rc < 0)
    {
      int err = errno;
      printf("S_PARM 1/%u rc=%d errno=%d\n", o->fps, rc, err);
      if (o->fps_explicit || (err != ENOTTY && err != ENOTSUP))
        {
          return -1;
        }

      puts("S_PARM unsupported, using device default");
    }
  else if (!o->quiet)
    {
      printf("S_PARM 1/%u rc=%d\n", o->fps, rc);
    }

  if (ioctl(cam->fd, VIDIOC_REQBUFS, (uintptr_t)&req) < 0)
    {
      return failure("REQBUFS");
    }

  if (req.count != o->nbufs)
    {
      printf("REQBUFS granted %u of %u\n", (unsigned)req.count, o->nbufs);
      return -1;
    }

  for (unsigned int i = 0; i < o->nbufs; i++)
    {
      struct slot *s = &cam->slots[i];
      if (o->memory == V4L2_MEMORY_USERPTR)
        {
          /* Extra slack also backs the +1 negative probe safely. */

          s->data = memalign(32, o->bytes + GUARD + 32);
          if (!s->data)
            {
              return failure("memalign");
            }

          memset(s->data + o->bytes, CANARY, GUARD);
        }
      else
        {
          struct v4l2_buffer b =
            {
              .type = CAPTURE, .memory = o->memory, .index = i
            };

          if (ioctl(cam->fd, VIDIOC_QUERYBUF, (uintptr_t)&b) < 0)
            {
              return failure("QUERYBUF");
            }

          if (b.length != o->bytes || b.index != i)
            {
              puts("unexpected QUERYBUF layout");
              return -1;
            }

          s->data = mmap(NULL, b.length, PROT_READ | PROT_WRITE,
                         MAP_SHARED, cam->fd, b.m.offset);
          if (s->data == MAP_FAILED)
            {
              s->data = NULL;
              return failure("mmap");
            }
        }
    }

  return 0;
}

static int enqueue(struct camera *cam, unsigned int i)
{
  struct slot *s = &cam->slots[i];
  struct v4l2_buffer b =
    {
      .type = CAPTURE, .memory = cam->opt->memory,
      .index = i, .length = cam->opt->bytes
    };

  if (s->queued || guard(cam, i) < 0)
    {
      return -1;
    }

  if (b.memory == V4L2_MEMORY_USERPTR)
    {
      b.m.userptr = (uintptr_t)s->data;
    }

  if (ioctl(cam->fd, VIDIOC_QBUF, (uintptr_t)&b) < 0)
    {
      return failure("QBUF");
    }

  s->queued = true;
  return 0;
}

static int queue_all(struct camera *cam)
{
  for (unsigned int i = 0; i < cam->opt->nbufs; i++)
    {
      if (enqueue(cam, i) < 0)
        {
          return -1;
        }
    }

  return 0;
}

/* A spurious POLLIN or EINTR must never reset the frame deadline. */

static int dequeue(struct camera *cam, struct v4l2_buffer *b, int64_t *t2)
{
  const struct options *o = cam->opt;
  struct pollfd pfd = { .fd = cam->fd, .events = POLLIN };
  int64_t start = now_us();
  if (start < 0)
    {
      return -1;
    }

  for (;;)
    {
      int64_t now = now_us();
      int64_t left = start + (int64_t)o->timeout * 1000 - now;
      int ret;

      if (now < 0)
        {
          return -1;
        }

      pfd.revents = 0;
      ret = left <= 0 ? 0 : poll(&pfd, 1, (int)((left + 999) / 1000));
      if (!ret)
        {
          if (!o->quiet)
            {
              printf("timeout %u ms\n", o->timeout);
            }
          return -ETIMEDOUT;
        }

      if (ret < 0)
        {
          if (errno == EINTR)
            {
              continue;
            }

          return failure("poll");
        }

      if (!(pfd.revents & POLLIN) ||
          (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)))
        {
          printf("poll revents=0x%x\n", (unsigned)pfd.revents);
          return -1;
        }

      memset(b, 0, sizeof(*b));
      b->type = CAPTURE;
      b->memory = o->memory;
      if (ioctl(cam->fd, VIDIOC_DQBUF, (uintptr_t)b) < 0)
        {
          if (errno == EAGAIN || errno == EINTR)
            {
              continue;
            }

          return failure("DQBUF");
        }

      *t2 = now_us();
      if (*t2 < 0 || b->index >= o->nbufs || !cam->slots[b->index].queued ||
          b->type != CAPTURE || b->memory != o->memory ||
          (o->memory == V4L2_MEMORY_USERPTR &&
           b->m.userptr != (uintptr_t)cam->slots[b->index].data))
        {
          puts("invalid DQBUF ownership");
          return -1;
        }

      cam->slots[b->index].queued = false;
      return guard(cam, b->index);
    }
}

static int inspect(const struct camera *cam, unsigned int index)
{
  const struct options *o = cam->opt;
  const uint8_t *data = cam->slots[index].data;
  bool rgb565 = o->format == V4L2_PIX_FMT_RGB565;
  unsigned int lo = UINT_MAX;
  unsigned int hi = 0;
  unsigned int nonzero = 0;
  unsigned int nonff = 0;
  uint64_t sum = 0;

  for (unsigned int i = 0; i < o->bytes; i += 2)
    {
      unsigned int v = o->format == V4L2_PIX_FMT_UYVY ? data[i + 1] : data[i];
      if (rgb565)
        {
          v |= (unsigned int)data[i + 1] << 8;
        }

      lo = v < lo ? v : lo;
      hi = v > hi ? v : hi;
      sum += v;
      nonzero += (data[i] != 0) + (data[i + 1] != 0);
      nonff += (data[i] != 255) + (data[i + 1] != 255);
    }

  printf("%s min=%u max=%u mean=", rgb565 ? "RGB565-LE" : "Y", lo, hi);
  decimal(sum * 1000 / (o->bytes / 2));
  printf(" nonzero=");
  decimal((uint64_t)nonzero * 100000 / o->bytes);
  printf("%%\nhex");
  for (unsigned int i = 0; i < 32 && i < o->bytes; i++)
    {
      printf(" %02x", (unsigned)data[i]);
    }

  putchar('\n');
  if (!nonzero || !nonff)
    {
      printf("fake frame all %s\n", nonzero ? "0xff" : "0x00");
      return -1;
    }

  return 0;
}

static bool valid_frame(const struct camera *cam, const struct v4l2_buffer *b)
{
  if (b->bytesused != cam->opt->bytes || (b->flags & V4L2_BUF_FLAG_ERROR))
    {
      if (!cam->opt->quiet)
        {
          printf("bad frame bytesused=%u expected=%u flags=0x%x\n",
                 (unsigned)b->bytesused, cam->opt->bytes, (unsigned)b->flags);
        }
      return false;
    }

  return true;
}

static int stream(struct camera *cam, int64_t start)
{
  const struct options *o = cam->opt;
  unsigned int ok = 0;
  unsigned int errors = 0;
  unsigned int timeouts = 0;
  unsigned int samples = 0;
  uint64_t total = 0;
  uint64_t peak = 0;
  int64_t end = start;
  int ret = 0;

  for (unsigned int n = 0; n < o->count; n++)
    {
      struct v4l2_buffer b;
      int64_t t2;
      int rc = dequeue(cam, &b, &t2);
      if (rc < 0)
        {
          ret = -1;
          end = now_us();
          if (rc == -ETIMEDOUT)
            {
              timeouts++;
              continue;
            }

          break;
        }

      end = t2;
      int64_t t1 = eof_us(&b);
      if (!o->quiet)
        {
          printf("frame=%u seq=%u idx=%u T1_us=", n + 1,
                 (unsigned)b.sequence, (unsigned)b.index);
          print_time(t1);
          printf(" T2_us=");
          print_time(t2);
          putchar('\n');
        }
      if (b.flags & V4L2_BUF_FLAG_ERROR)
        {
          errors++;
        }

      if (valid_frame(cam, &b))
        {
          ok++;
          if (t1 > 0 && t1 <= t2)
            {
              uint64_t delta = t2 - t1;
              total += delta;
              peak = delta > peak ? delta : peak;
              samples++;
            }
          else
            {
              if (!o->quiet)
                {
                  puts("invalid or non-comparable T1");
                }
              ret = -1;
            }
        }
      else
        {
          ret = -1;
        }

      if (n + 1 < o->count && enqueue(cam, b.index) < 0)
        {
          ret = -1;
          break;
        }
    }

  printf("ok=%u error_flags=%u timeouts=%u fps=", ok, errors, timeouts);
  if (end > start)
    {
      decimal((uint64_t)ok * 1000000000 / (end - start));
    }
  else
    {
      printf("N/A");
    }

  printf(" samples=%u T1->T2_ms ", samples);
  if (samples)
    {
      printf("avg=");
      decimal(total / samples);
      printf(" max=");
      decimal(peak);
      putchar('\n');
    }
  else
    {
      puts("avg=N/A max=N/A");
    }

  return ret;
}

static uint32_t checksum(const volatile uint8_t *p, unsigned int size)
{
  uint32_t hash = 2166136261u;
  while (size--)
    {
      hash = (hash ^ *p++) * 16777619u;
    }

  return hash;
}

static int exhaust(struct camera *cam)
{
  const struct options *o = cam->opt;
  struct v4l2_buffer b;
  struct timespec delay = { .tv_nsec = 300000000 };
  int64_t t2;

  for (unsigned int i = 0; i < o->nbufs; i++)
    {
      if (dequeue(cam, &b, &t2) < 0 || !valid_frame(cam, &b))
        {
          return -1;
        }

      struct slot *s = &cam->slots[b.index];
      s->hash = checksum(s->data, o->bytes);
    }

  while (nanosleep(&delay, &delay) < 0)
    {
      if (errno != EINTR)
        {
          return failure("nanosleep");
        }
    }

  for (unsigned int i = 0; i < o->nbufs; i++)
    {
      struct slot *s = &cam->slots[i];
      if (guard(cam, i) < 0 || s->hash != checksum(s->data, o->bytes))
        {
          printf("held buffer changed index=%u\n", i);
          return -1;
        }
    }

  printf("held=%u stable=300ms\n", o->nbufs);
  int64_t resume = now_us();
  if (resume < 0 || queue_all(cam) < 0 || dequeue(cam, &b, &t2) < 0 ||
      !valid_frame(cam, &b))
    {
      return -1;
    }

  /* Sequence may reset when the FIFO runs dry. Check EOF instead. */

  int64_t eof = eof_us(&b);
  printf("resumed seq=%u bytesused=%u\n", (unsigned)b.sequence,
         (unsigned)b.bytesused);
  if (eof < resume || eof > t2)
    {
      puts("stale or invalid recovery timestamp");
      return -1;
    }

  return 0;
}

enum test
{
  SINGLE, STREAM, ROUND, EXHAUST
};

static int capture(const struct options *o, enum test test)
{
  struct camera cam = { .opt = o, .fd = -1 };
  enum v4l2_buf_type type = CAPTURE;
  int ret = -1;

  if (prepare(&cam) < 0 || queue_all(&cam) < 0)
    {
      goto out;
    }

  int64_t start = now_us();
  if (start < 0)
    {
      goto out;
    }

  if (ioctl(cam.fd, VIDIOC_STREAMON, (uintptr_t)&type) < 0)
    {
      failure("STREAMON");
      goto out;
    }

  cam.running = true;
  if (test == STREAM)
    {
      ret = stream(&cam, start);
    }
  else if (test == EXHAUST)
    {
      ret = exhaust(&cam);
    }
  else
    {
      unsigned int frames = test == SINGLE ? 1 : 5;
      for (unsigned int i = 0; i < frames; i++)
        {
          struct v4l2_buffer b;
          int64_t t2;
          if (dequeue(&cam, &b, &t2) < 0 || !valid_frame(&cam, &b))
            {
              goto out;
            }

          if (test == SINGLE)
            {
              printf("bytesused=%u\n", (unsigned)b.bytesused);
              ret = inspect(&cam, b.index);
              goto out;
            }

          if (i + 1 < frames && enqueue(&cam, b.index) < 0)
            {
              goto out;
            }
        }

      ret = 0;
    }

out:
  return finish(&cam) < 0 ? -1 : ret;
}

static int negative(const struct options *o, unsigned int probe)
{
  struct camera cam = { .opt = o, .fd = -1 };
  enum v4l2_buf_type type = CAPTURE;
  int ret = -1;
  int rc;
  int err;

  if (!probe)
    {
      struct v4l2_format fmt = { .type = CAPTURE };
      fmt.fmt.pix.width = 123;
      fmt.fmt.pix.height = 45;
      fmt.fmt.pix.pixelformat = v4l2_fourcc('B', 'A', 'D', '!');
      cam.fd = open(o->path, O_RDWR | O_NONBLOCK);
      if (cam.fd < 0)
        {
          return failure("open");
        }

      rc = ioctl(cam.fd, VIDIOC_S_FMT, (uintptr_t)&fmt);
      err = rc < 0 ? errno : 0;
      printf("S_FMT BAD! 123x45 rc=%d errno=%d\n", rc, err);
    }
  else
    {
      if (prepare(&cam) < 0)
        {
          goto out;
        }

      struct v4l2_buffer b =
        {
          .type = CAPTURE, .memory = V4L2_MEMORY_USERPTR,
          .length = o->bytes - (probe == 1),
          .m.userptr = (uintptr_t)cam.slots[0].data + (probe == 2)
        };

      rc = ioctl(cam.fd, VIDIOC_QBUF, (uintptr_t)&b);
      err = rc < 0 ? errno : 0;
      printf("QBUF len=%u offset=%u rc=%d errno=%d\n", (unsigned)b.length,
             (unsigned)(b.m.userptr & 31), rc, err);
      if (rc >= 0)
        {
          rc = ioctl(cam.fd, VIDIOC_STREAMON, (uintptr_t)&type);
          err = rc < 0 ? errno : 0;
          cam.running = rc >= 0;
          printf("STREAMON rc=%d errno=%d\n", rc, err);
        }
    }

  /* Device and resource failures are not evidence of input validation. */

  if (err == EINVAL || err == ERANGE || err == ENOTSUP || err == EFAULT ||
      err == ENOSPC || err == EMSGSIZE)
    {
      ret = 0;
    }

out:
  return finish(&cam) < 0 ? -1 : ret;
}

static const char *result(int rc)
{
  return rc == 0 ? "[PASS]" : "[FAIL]";
}

int main(int argc, char **argv)
{
  struct options o =
    {
      .path = "/dev/video0", .width = 640, .height = 480,
      .format = V4L2_PIX_FMT_YUYV, .memory = V4L2_MEMORY_MMAP,
      .count = 60, .nbufs = 2, .timeout = 2000, .fps = 20
    };

  int ret = 0;
  if (argc < 2 || parse(argc, argv, &o) < 0)
    {
      goto usage;
    }

  const char *cmd = argv[1];
  o.quiet = o.quiet && !strcmp(cmd, "stream");
  if (!strcmp(cmd, "neg"))
    {
      o.memory = V4L2_MEMORY_USERPTR;
      o.nbufs = 1;
    }

  if (!o.quiet)
    {
      printf("%s %s %ux%u %s %s b=%u t=%ums\n", cmd, o.path, o.width, o.height,
             o.format == V4L2_PIX_FMT_UYVY ? "uyvy" :
             o.format == V4L2_PIX_FMT_YUYV ? "yuyv" : "rgb565",
             o.memory == V4L2_MEMORY_MMAP ? "mmap" : "userptr",
             o.nbufs, o.timeout);
    }
  if (!strcmp(cmd, "single"))
    {
      ret = capture(&o, SINGLE);
    }
  else if (!strcmp(cmd, "stream"))
    {
      ret = capture(&o, STREAM);
    }
  else if (!strcmp(cmd, "neg"))
    {
      static const char *const names[] =
        {
          "invalid format", "short USERPTR", "unaligned USERPTR"
        };

      for (unsigned int i = 0; i < 3; i++)
        {
          int rc = negative(&o, i);
          printf("%s %s\n", result(rc), names[i]);
          if (rc < 0)
            {
              ret = -1;
            }
        }
    }
  else if (!strcmp(cmd, "stress"))
    {
      for (unsigned int i = 1; i <= 10; i++)
        {
          ret = capture(&o, ROUND);
          printf("%s round=%u/10 target=5\n", result(ret), i);
          if (ret < 0)
            {
              break;
            }
        }

      if (!ret)
        {
          ret = capture(&o, EXHAUST);
          printf("%s FIFO drain and recovery\n", result(ret));
        }
    }
  else
    {
      goto usage;
    }

  if (o.quiet)
    {
      return ret ? EXIT_FAILURE : EXIT_SUCCESS;
    }

  if (o.memory == V4L2_MEMORY_USERPTR && !ret && strcmp(cmd, "neg"))
    {
      printf("guard=0xa5 intact bytes=%u per buffer\n", GUARD);
    }

  printf("%s bk_camtest %s\n", result(ret), cmd);
  return ret ? EXIT_FAILURE : EXIT_SUCCESS;

usage:
  puts("bk_camtest single|stream|neg|stress [-d DEV] [-w W] [-h H]\n"
       "  [-f yuyv|uyvy|rgb565] [-b 1..4] [-m mmap|userptr] [-c N] [-t MS]\n"
       "  [-r FPS (1..120, default 20)] [-q (stream summary only)]\n"
       "  BK7258 GC2145: use -f uyvy (default: yuyv)");
  return EXIT_FAILURE;
}
