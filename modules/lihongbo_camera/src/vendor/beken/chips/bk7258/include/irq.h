/****************************************************************************
 * vendor_beken/chips/bk7258/include/irq.h
 * AI-assisted: BK7258 CP(CPU0) ICU 源号到 NuttX IRQ 号映射，待实板复核
 *
 * 映射规则：NuttX IRQ = BK7258_IRQ_FIRST(16) + ICU 源号(0..63)。
 * ICU 源号来自 cp/middleware/soc/bk7258/soc/icu_map.h。
 ****************************************************************************/

#ifndef __VENDOR_BEKEN_CHIPS_BK7258_INCLUDE_IRQ_H
#define __VENDOR_BEKEN_CHIPS_BK7258_INCLUDE_IRQ_H

#define BK7258_IRQ_FIRST            16
#define BK7258_EXTERNAL_IRQS        64

/* ICU source -> NuttX IRQ (source + 16) */

#define BK7258_IRQ_DMA0_NSEC        (BK7258_IRQ_FIRST + 0)
#define BK7258_IRQ_ENC_SEC          (BK7258_IRQ_FIRST + 1)
#define BK7258_IRQ_ENC_NSEC         (BK7258_IRQ_FIRST + 2)
#define BK7258_IRQ_TIMER0           (BK7258_IRQ_FIRST + 3)
#define BK7258_IRQ_UART0            (BK7258_IRQ_FIRST + 4)
#define BK7258_IRQ_PWM              (BK7258_IRQ_FIRST + 5)
#define BK7258_IRQ_I2C0             (BK7258_IRQ_FIRST + 6)
#define BK7258_IRQ_SPI0             (BK7258_IRQ_FIRST + 7)
#define BK7258_IRQ_TIMER1           (BK7258_IRQ_FIRST + 13)
#define BK7258_IRQ_I2C1             (BK7258_IRQ_FIRST + 14)
#define BK7258_IRQ_UART1            (BK7258_IRQ_FIRST + 15)
#define BK7258_IRQ_UART2            (BK7258_IRQ_FIRST + 16)
#define BK7258_IRQ_SPI1             (BK7258_IRQ_FIRST + 17)
#define BK7258_IRQ_ETHERNET         (BK7258_IRQ_FIRST + 48)
#define BK7258_IRQ_SCALE0           (BK7258_IRQ_FIRST + 49)
#define BK7258_IRQ_YUVB             (BK7258_IRQ_FIRST + 58) /* icu_map.h:88 */
#define BK7258_IRQ_MAILBOX          (BK7258_IRQ_FIRST + 63)

#define NR_IRQS                     (BK7258_IRQ_FIRST + BK7258_EXTERNAL_IRQS)

#endif /* __VENDOR_BEKEN_CHIPS_BK7258_INCLUDE_IRQ_H */