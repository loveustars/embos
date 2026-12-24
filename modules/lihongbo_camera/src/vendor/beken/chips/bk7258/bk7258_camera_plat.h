// AI-assisted: BK7258 相机 P0 平台契约与引脚约束，CP/CPU0
#pragma once
#include <nuttx/config.h>
#include <stdint.h>
#include <stdbool.h>
#include <sys/time.h>
#include <time.h>
#include <nuttx/video/imgdata.h>
#include <nuttx/video/gc2145.h>

#ifdef CONFIG_SMP
#  error "P2 requires a single NuttX CPU and exclusive CP ownership"
#endif

/* Secure CP. reg_base.h:19-28 and icu_map.h:88 (SDK 398cab28). */

uintptr_t bk7258_camera_soc_offset(void);
int bk7258_camera_irq(unsigned int source);

/* Logical functions. Only GPIO27..39,42,43,49 belong to the camera. */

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
int bk7258_camera_od_release(unsigned int pin, bool release);
int bk7258_camera_input(unsigned int pin);

/* Verify RESET and XCLK timing on the board. */
void bk7258_camera_reset_delay(void);
void bk7258_camera_xclk_settle(void);
int bk7258_camera_cis_on(unsigned int sel, unsigned int div);
void bk7258_camera_cis_off(void);

int bk7258_camera_yuv_on(void);
void bk7258_camera_yuv_off(void);

/* IRQ-safe, nonblocking hooks. idle includes outstanding PSRAM
 * writes. fence MUST block this bus master and drain all outstanding writes
 * before returning, or fail-stop the system. Upper close ignores errors.
 * clear_pending must clear the mapped NVIC pending bit, not the peripheral.
 */
bool bk7258_camera_yuv_idle(void);
void bk7258_camera_fence(uintptr_t target, size_t bytes);
void bk7258_camera_clear_pending(int irq);

#if defined(CONFIG_BK7258_CAMERA_CUSTOM_TIME) && \
    !defined(BK7258_CAMERA_CUSTOM_TIME)
#  define BK7258_CAMERA_CUSTOM_TIME 1
#endif

int bk7258_camera_gettime(struct timeval *tv);

/* Call once after PSRAM setup and exclusive window reservation.
 * drained() must be IRQ-safe, nonblocking and confirm all outstanding
 * YUV writes have completed. NULL revokes readiness while inactive.
 */

int bk7258_camera_psram_set_ready(bool (*drained)(void));
bool bk7258_camera_psram_ready(void);
bool bk7258_camera_addr_is_dma_valid(uintptr_t start, size_t bytes);
void *bk7258_camera_psram_alloc(size_t alignment, size_t bytes);
void bk7258_camera_psram_free(void *ptr);

int bk7258_camera_i2c(struct i2c_master_s **bus);
struct imgdata_s *bk7258_dvp_bind(struct gc2145_s *sensor);
int bk7258_camera_initialize(void);
