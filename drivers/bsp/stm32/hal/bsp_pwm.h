/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_pwm.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-16
 * @brief     : STM32 PWM驱动头文件
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.Initial version
 *
 *******************************************************************************
 */
#ifndef __BSP_PWM_H__
#define __BSP_PWM_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported define -----------------------------------------------------------*/
/**
 * @brief 通道号转换为HAL通道值
 */
#define TIM_CH_TO_HAL_CHANNEL(ch)  ((uint32_t)((ch - 1) << 2))  // 等价于 (ch-1)*4

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/
/* Exported variable prototypes ----------------------------------------------*/
/* Exported function prototypes ----------------------------------------------*/
int bsp_pwm_tim3_init(void);

int bsp_pwm_init_timer(uint8_t tim_num);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_PWM_H__ */
