/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_tim.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-16
 * @brief     : STM32定时器驱动接口，提供TIM1初始化
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 声明TIM1初始化与句柄
 *
 *******************************************************************************
 */
#ifndef __BSP_TIM_H__
#define __BSP_TIM_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "board.h"

/* Exported types ------------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/
extern TIM_HandleTypeDef htim1; /**< TIM1句柄，用于100kHz PWM输出 */

/* Exported functions --------------------------------------------------------*/
void MX_TIM1_Init(void);

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_TIM_H__ */

