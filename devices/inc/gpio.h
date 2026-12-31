/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : gpio.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2024-09-26
 * @brief     : GPIO (General Purpose Input/Output) driver interface
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 定义通用GPIO驱动接口、引脚模式与中断类型
 *
 *******************************************************************************
 */
#ifndef __GPIO_H__
#define __GPIO_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/**
  Pin Id          | Hardware Resource
  :---------------|:-----------------------
    0 ..  15      | PORTA 0..15
   16 ..  31      | PORTB 0..15
   32 ..  47      | PORTC 0..15
   48 ..  63      | PORTD 0..15
   64 ..  79      | PORTE 0..15
   80 ..  95      | PORTF 0..15
   96 .. 111      | PORTG 0..15
  112 .. 127      | PORTH 0..15
  128 .. 143      | PORTI 0..15
  144 .. 159      | PORTJ 0..15
  160 .. 175      | PORTK 0..15
  176 .. 191      | PORTM 0..15
  192 .. 207      | PORTN 0..15
  208 .. 223      | PORTO 0..15
  224 .. 239      | PORTP 0..15
  240 .. 255      | PORTZ 0..15
*/
/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported define -----------------------------------------------------------*/
#define PIN_IRQ_PIN_NONE                -1  /**< 未绑定中断的引脚编号 */

/* Exported typedef ----------------------------------------------------------*/
/**
 * @brief GPIO pin mode configurations
 */
typedef enum {
    PIN_INPUT,                  /**< Configure pin as input */
    PIN_OUTPUT_PP,              /**< Configure pin as push-pull output */
    PIN_OUTPUT_OD               /**< Configure pin as open-drain output */
} pin_mode_t;

/**
 * @brief GPIO pull resistor configurations
 */
typedef enum {
    PIN_PULL_NONE,              /**< No pull-up and pull-down resistor */
    PIN_PULL_UP,                /**< pull-up resistor */
    PIN_PULL_DOWN               /**< pull-down resistor */
} pin_pull_t;

/**
 * @brief GPIO中断触发边沿
 */
typedef enum {
    PIN_EVENT_RISING_EDGE,    /**< Rising-edge */
    PIN_EVENT_FALLING_EDGE,   /**< Falling-edge */
    PIN_EVENT_EITHER_EDGE     /**< Either edge (rising and falling) */
} pin_event_t;

/**
 * @brief GPIO interrupt handler structure
 */
struct pin_irq_hdr {
    int16_t         pin;         /**< GPIO pin number */
    pin_event_t     event;       /**< Interrupt trigger event */
    void (*hdr)(void *args);     /**< Interrupt handler function */
    void             *args;      /**< Argument passed to the interrupt handler */
};

/**
 * @brief GPIO底层硬件操作集，由BSP注册
 */
struct gpio_ops {
    void    (*set_mode)     (uint32_t pin_id, pin_mode_t mode, pin_pull_t pull_resistor); /**< 配置引脚模式与上下拉 */
    void    (*write)        (uint32_t pin_id, uint8_t value);                             /**< 写引脚电平 */
    uint8_t (*read)         (uint32_t pin_id);                                            /**< 读引脚电平 */
    int     (*attach_irq)   (uint32_t pin_id, pin_event_t event, void (*hdr)(void *args), void *args); /**< 绑定中断回调 */
    int     (*detach_irq)   (uint32_t pin_id);                                            /**< 解绑中断回调 */
    int     (*irq_enable)   (uint32_t pin_id, uint32_t enabled);                          /**< 使能或关闭引脚中断 */
    int     (*get)          (const char *name);                                           /**< 由引脚名解析pin_id */
};

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/
int     gpio_get        (const char *name);
void    gpio_set_mode   (uint32_t pin_id, pin_mode_t mode, pin_pull_t pull_resistor);
void    gpio_write      (uint32_t pin_id, uint8_t value);
uint8_t gpio_read       (uint32_t pin_id);
int     gpio_attach_irq (uint32_t pin_id, pin_event_t event, void (*hdr)(void *args), void *args);
int     gpio_detach_irq (uint32_t pin_id);
int     gpio_irq_enable (uint32_t pin_id, uint32_t enabled);
int     gpio_register   (const struct gpio_ops *ops);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __GPIO_H__ */
