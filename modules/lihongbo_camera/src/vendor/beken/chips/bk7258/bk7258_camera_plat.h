// AI-assisted: BK7258 相机 P0 平台契约与引脚约束，已人工校验
#pragma once
#include <nuttx/config.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/time.h>
#include <time.h>
#include <nuttx/video/imgdata.h>
#include <nuttx/video/gc2145.h>

#ifdef CONFIG_SMP
#  error "P2 requires a single NuttX CPU and exclusive AP ownership"
#endif

/* DevKit beken_genie VGA probe (2026-12-15), SOC_ADDR_OFFSET = 0.
 * YUV_BUF 0x48020000 + 0x0c DEV_STATUS read 0x00000000 three times
 * during capture. Zero cannot establish idle or completion of writes.
 * SYS_CTRL 0x44010000   before       running      after close
 *               +0x28   0x0000000c   0x0027800c   0x0027800c
 *               +0x30   0xc70a8095   0xdf0a8095   0xcf0a8095
 *               +0x34   0x00000000   0x00000209   0x00000000
 *               +0x40   0x60000480   0x60002500   0x60002580
 * Reference only. Never replay entire shared registers. Confirm the
 * NuttX security domain before binding the BSP address offset.
 */

/* TODO(P0): strong BSP hooks only. No guessed address, IRQ or DMA fallback.
 * reg_base.h:19-28 SPE=0, non-SPE=0x10000000. icu_map.h:88 external
 * source 58, Group1. Map it to a NuttX IRQ, not a raw NVIC index.
 */
uintptr_t bk7258_camera_soc_offset(void);
int bk7258_camera_irq(unsigned int source);
#ifndef SOC_ADDR_OFFSET
#  define SOC_ADDR_OFFSET bk7258_camera_soc_offset() /* reg_base.h:19-28 */
#endif
#ifndef BK7258_IRQ_YUVB
#  define BK7258_IRQ_YUVB bk7258_camera_irq(58) /* icu_map.h:88 */
#endif

/* Logical functions, NOT hardware mux encodings. TODO(P0): reserve only
 * these pins, save/restore previous owners, reject conflicts atomically.
 * Never enable DVP_DIAG_DEBUG GPIO2/3/4/5/44/45/46 (LCD1 conflict).
 */
enum bk_cam_mux
{
  CAM_GPIO, CAM_CIS_AUXS, CAM_PCLK, CAM_HSYNC, CAM_VSYNC,
  CAM_D0, CAM_D1, CAM_D2, CAM_D3, CAM_D4, CAM_D5, CAM_D6, CAM_D7
};

enum bk_cam_pin
{
  CAM_XCLK_PIN = 27, CAM_RESET_PIN = 28, CAM_PCLK_PIN = 29,
  CAM_SCL_PIN = 42, CAM_SDA_PIN = 43, CAM_POWER_PIN = 49
};

int bk7258_camera_claim(void);
void bk7258_camera_release(void);
int bk7258_camera_mux(unsigned int pin, enum bk_cam_mux func);
int bk7258_camera_output(unsigned int pin, bool high);
int bk7258_camera_od_init(unsigned int pin);
void bk7258_camera_od_release(unsigned int pin, bool release);
bool bk7258_camera_input(unsigned int pin);

/* TODO(P0): measure RESET low and XCLK settle time on the board. */
void bk7258_camera_reset_delay(void);
void bk7258_camera_xclk_settle(void);
int bk7258_camera_cis_on(unsigned int sel, unsigned int div);
void bk7258_camera_cis_off(void);

/* TODO(P0): atomic acquire/rollback of VIDP power, YUVBUF and shared H264
 * gates, CPU/PSRAM vote and AP IRQ routing. Start with NVIC line masked.
 * yuv_buf_driver.c:49-60,112-120. Release only our votes.
 */
int bk7258_camera_yuv_on(void);
void bk7258_camera_yuv_off(void);

/* TODO(P0): IRQ-safe, nonblocking hooks. idle includes outstanding PSRAM
 * writes. fence MUST block this bus master and drain all outstanding writes
 * before returning, or fail-stop the system. Upper close ignores errors.
 * clear_pending must clear the mapped NVIC pending bit, not the peripheral.
 */
bool bk7258_camera_yuv_idle(void);
void bk7258_camera_fence(uintptr_t target, size_t bytes);
void bk7258_camera_clear_pending(int irq);
/* TODO(P0): verify ISR safety and tick precision. Same epoch as app T2. */
#ifndef BK7258_CAMERA_CUSTOM_TIME
static inline int bk7258_camera_gettime(struct timeval *tv)
{
  struct timespec ts;
  int ret = clock_gettime(CLOCK_MONOTONIC, &ts);
  if (ret == 0)
    {
      tv->tv_sec = ts.tv_sec;
      tv->tv_usec = ts.tv_nsec / 1000;
    }

  return ret;
}
#else
int bk7258_camera_gettime(struct timeval *tv);
#endif

/* TODO(P0): identity-mapped DMA PSRAM only. Check the entire half-open
 * interval, ownership and aliases. Allocator metadata outside payload
 * cache lines. No sleeping in alloc/free (REQBUFS runs IRQ-masked).
 */
bool bk7258_camera_addr_is_dma_valid(uintptr_t start, size_t bytes);
void *bk7258_camera_psram_alloc(size_t alignment, size_t bytes);
void bk7258_camera_psram_free(void *ptr);

int bk7258_camera_i2c(struct i2c_master_s **bus);
struct imgdata_s *bk7258_dvp_bind(struct gc2145_s *sensor);
int bk7258_camera_initialize(void);
