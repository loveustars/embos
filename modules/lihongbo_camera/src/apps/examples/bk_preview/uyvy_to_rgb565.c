/* AI-assisted: nearest-neighbor 3:1 sampling and BT.601 limited range. */
#include "uyvy_to_rgb565.h"
#include <errno.h>

#ifndef UV_SWAP
#  define UV_SWAP 0
#endif

#if UV_SWAP != 0 && UV_SWAP != 1
#  error "UV_SWAP must be 0 (UYVY) or 1 (VYUY)"
#endif

/* Clamp before shifting so even negative inputs have defined behavior. */
static inline uint32_t sat_q8(int32_t value)
{
  return value <= 0 ? 0u : value >= (255 << 8) ? 255u : (uint32_t)value >> 8;
}

static inline uint16_t pixel(const uint8_t *pair, uint8_t y)
{
  int32_t u = pair[UV_SWAP ? 2 : 0] - 128;
  int32_t v = pair[UV_SWAP ? 0 : 2] - 128;
  int32_t luma = 298 * (y - 16) + 128;
  uint32_t r = sat_q8(luma + 409 * v);
  uint32_t g = sat_q8(luma - 100 * u - 208 * v);
  uint32_t b = sat_q8(luma + 516 * u);

  return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}

int preview_uyvy640x480_to_rgb565_160x160(const uint8_t *src_uyvy,
                                         size_t src_bytes,
                                         uint16_t *dst_rgb565,
                                         size_t dst_pixels)
{
  if (!src_uyvy || !dst_rgb565 || src_bytes < PREVIEW_BYTES ||
      dst_pixels < PREVIEW_PIXELS)
    {
      return -EINVAL;
    }

  for (unsigned int dy = 0; dy < PREVIEW_EDGE; dy++)
    {
      const uint8_t *p = src_uyvy + (3 * dy * PREVIEW_WIDTH + 80) * 2;
      /* dx = 2k, 2k+1 sample x = 80+6k, 83+6k. The second pixel
       * uses Y1 in the NEXT pair. Six input pixels span 12 bytes.
       */
      for (unsigned int dx = 0; dx < PREVIEW_EDGE; dx += 2, p += 12)
        {
          *dst_rgb565++ = pixel(p, p[1]);
          *dst_rgb565++ = pixel(p + 4, p[7]);
        }
    }

  return 0;
}
