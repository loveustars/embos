/* AI-assisted: BK7258 preview, packed UYVY to native RGB565. */
#ifndef BK_PREVIEW_UYVY_TO_RGB565_H
#define BK_PREVIEW_UYVY_TO_RGB565_H

#include <stddef.h>
#include <stdint.h>

#define PREVIEW_WIDTH       640u
#define PREVIEW_HEIGHT      480u
#define PREVIEW_BYTES       (PREVIEW_WIDTH * PREVIEW_HEIGHT * 2u)
#define PREVIEW_EDGE        160u
#define PREVIEW_PIXELS      (PREVIEW_EDGE * PREVIEW_EDGE)

/* Non-overlapping packed buffers. Returns 0 or -EINVAL. The LCD driver
 * accepts little-endian words and handles the wire byte order itself.
 * Build uyvy_to_rgb565.c with -DUV_SWAP=1 to check VYUY on a color chart.
 */
int preview_uyvy640x480_to_rgb565_160x160(const uint8_t *src_uyvy,
                                         size_t src_bytes,
                                         uint16_t *dst_rgb565,
                                         size_t dst_pixels);

#endif
