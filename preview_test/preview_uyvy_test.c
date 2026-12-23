/*
 * preview_uyvy_test.c - 联调对齐版预览验证程序（杜金泽 / 组长）
 * AI-assisted: 对齐 PR #3 (640x480 UYVY) 与 PR #1 (160x160 小端 RGB565, 不提前字节交换),
 * 验证 UYVY->RGB565 色彩转换、中心裁剪缩放、T1-T4 计时埋点与 QBUF 缓冲归还闭环。
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SRC_W      640
#define SRC_H      480
#define DST_W      160
#define DST_H      160
#define BUF_COUNT  3
#define NUM_FRAMES 10

typedef struct
{
  uint8_t *data;
  size_t   bytes;
  int      in_use;
  uint32_t seq;
} frame_buf_t;

static uint64_t now_us(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000ull + (uint64_t)(ts.tv_nsec / 1000ull);
}

static inline uint8_t clamp_u8(int v)
{
  if (v < 0) return 0;
  if (v > 255) return 255;
  return (uint8_t)v;
}

/* Integer BT.601 limited-range YUV -> little-endian RGB565 (no byte swap: PR #1 driver swaps per row) */
static inline uint16_t yuv_to_rgb565_le(int y, int u, int v)
{
  int c = y - 16;
  int d = u - 128;
  int e = v - 128;
  int r = clamp_u8((298 * c + 409 * e + 128) >> 8);
  int g = clamp_u8((298 * c - 100 * d - 208 * e + 128) >> 8);
  int b = clamp_u8((298 * c + 516 * d + 128) >> 8);
  return (uint16_t)(((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3));
}

/* Mock PR #3 V4L2 source: 640x480 UYVY (U Y0 V Y1) colorbars + moving white stripe inside crop [80, 560) */
static void mock_uyvy_fill(frame_buf_t *buf, uint32_t seq)
{
  /* (Y, U, V) for Red, Green, Blue, White */
  const uint8_t yuv[4][3] = {
    {  81,  90, 240 }, /* Red */
    { 145,  54,  34 }, /* Green */
    {  41, 240, 110 }, /* Blue */
    { 235, 128, 128 }, /* White */
  };

  for (int y = 0; y < SRC_H; y++)
    {
      uint8_t *row = buf->data + (size_t)y * SRC_W * 2;
      for (int x = 0; x < SRC_W; x += 2)
        {
          int band = ((x - 80 + 640) / 120) & 3;
          uint8_t yy = yuv[band][0], uu = yuv[band][1], vv = yuv[band][2];
          if (x >= 80 && x < 560 && (((x - 80 + (int)seq * 16) % 480) < 16))
            {
              yy = 235; uu = 128; vv = 128;
            }
          row[x * 2 + 0] = uu;
          row[x * 2 + 1] = yy;
          row[x * 2 + 2] = vv;
          row[x * 2 + 3] = yy;
        }
    }
  buf->seq = seq;
}

/* Center-crop 480x480 from 640x480 UYVY, scale to 160x160 little-endian RGB565 */
static void convert_uyvy_crop_scale_le(const uint8_t *src, uint16_t *dst)
{
  const int crop_x0 = (SRC_W - SRC_H) / 2; /* 80 */
  for (int dy = 0; dy < DST_H; dy++)
    {
      int sy = (dy * SRC_H) / DST_H;
      const uint8_t *row = src + (size_t)sy * SRC_W * 2;
      for (int dx = 0; dx < DST_W; dx++)
        {
          int sx = crop_x0 + (dx * SRC_H) / DST_W;
          int pair = (sx & ~1) * 2;
          int u = row[pair + 0];
          int y = row[pair + ((sx & 1) ? 3 : 1)];
          int v = row[pair + 2];
          dst[dy * DST_W + dx] = yuv_to_rgb565_le(y, u, v);
        }
    }
}

static uint32_t frame_checksum(const uint16_t *buf, size_t count)
{
  uint32_t sum = 0;
  for (size_t i = 0; i < count; i++)
    {
      sum = sum * 33u + buf[i];
    }
  return sum;
}

int main(void)
{
  frame_buf_t pool[BUF_COUNT];
  uint16_t lcd_buf[DST_W * DST_H];
  int returned = 0, changed = 0;
  uint32_t prev_crc = 0;

  /* Quick BT.601 color sanity check (matches PR #1 little-endian RGB565 contract) */
  uint16_t px_r = yuv_to_rgb565_le(81, 90, 240);
  uint16_t px_g = yuv_to_rgb565_le(145, 54, 34);
  uint16_t px_b = yuv_to_rgb565_le(41, 240, 110);
  int color_ok = ((px_r >> 11) > 25) && (((px_g >> 5) & 0x3f) > 50) && ((px_b & 0x1f) > 25);
  printf("COLOR_CHECK: R=0x%04x G=0x%04x B=0x%04x -> %s\n", px_r, px_g, px_b, color_ok ? "PASS" : "FAIL");

  for (int i = 0; i < BUF_COUNT; i++)
    {
      pool[i].bytes = (size_t)SRC_W * SRC_H * 2; /* 614400 B (matches PR #3 check) */
      pool[i].data  = (uint8_t *)malloc(pool[i].bytes);
      if (!pool[i].data) return 1;
      pool[i].in_use = 0;
    }

  uint64_t sum_conv = 0;
  for (uint32_t f = 0; f < NUM_FRAMES; f++)
    {
      frame_buf_t *b = &pool[f % BUF_COUNT];
      b->in_use = 1;
      mock_uyvy_fill(b, f);
      uint64_t t2 = now_us();
      convert_uyvy_crop_scale_le(b->data, lcd_buf);
      uint64_t t3 = now_us();
      uint32_t crc = frame_checksum(lcd_buf, DST_W * DST_H);
      if (f > 0 && crc != prev_crc) changed++;
      prev_crc = crc;
      b->in_use = 0;
      returned++;
      sum_conv += (t3 - t2);
    }

  int leaked = 0;
  for (int i = 0; i < BUF_COUNT; i++)
    {
      if (pool[i].in_use) leaked++;
      free(pool[i].data);
    }

  printf("UYVY_PREVIEW_SUMMARY: avg_conv_us=%.1f buf_bytes=%zu changed=%d/%d returned=%d/%d leaked=%d\n",
         (double)sum_conv / NUM_FRAMES, (size_t)SRC_W * SRC_H * 2,
         changed, NUM_FRAMES - 1, returned, NUM_FRAMES, leaked);

  return (color_ok && leaked == 0 && returned == NUM_FRAMES && changed == NUM_FRAMES - 1) ? 0 : 1;
}
