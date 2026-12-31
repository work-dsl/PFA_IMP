/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_hwtimer.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-16
 * @brief     : STM32 HWTIMER driver header file
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.Initial version
 *
 *******************************************************************************
 */
#ifndef __BSP_HWTIMER_H__
#define __BSP_HWTIMER_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "board.h"

/* Exported define -----------------------------------------------------------*/

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/
int bsp_hwtimer_init(void);

void bsp_hwtimer_period_elapsed_callback(TIM_HandleTypeDef *htim);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_HWTIMER_H__ */

