/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_dac.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-01
 * @brief     : STM32 DAC驱动接口
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : STM32 DAC驱动接口
 *
 *******************************************************************************
 */
#ifndef __BSP_DAC_H__
#define __BSP_DAC_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "bsp_conf.h"

/* Exported types ------------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

extern DAC_HandleTypeDef hdac1;

extern DAC_HandleTypeDef hdac3;

/* Exported functions --------------------------------------------------------*/

void MX_DAC1_Init(void);
void MX_DAC3_Init(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_DAC_H__ */

