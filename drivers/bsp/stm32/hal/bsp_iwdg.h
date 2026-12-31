/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_iwdg.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-21
 * @brief     : STM32独立看门狗BSP驱动接口
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 提供STM32 IWDG初始化接口
 *
 *******************************************************************************
 */
#ifndef __BSP_IWDG_H__
#define __BSP_IWDG_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/

/* Exported types ------------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
int bsp_iwdg_init(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_IWDG_H__ */
