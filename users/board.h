/**
  ******************************************************************************
  * @copyright   : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
  * @file        : board.h
  * @author      : ZJY
  * @version     : V1.0
  * @data        : 2025-12-16
  * @brief       : 板级初始化与错误处理接口
  * @attention   : None
  ******************************************************************************
  * @history     :
  *         V1.0 : 1.声明板级初始化与错误处理接口
  *
  *
  ******************************************************************************
  */
#ifndef __BOARD_H__
#define __BOARD_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "types.h"
#include "bsp_conf.h"

/* Exported define -----------------------------------------------------------*/

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/
void board_init(void);
void Error_Handler(void);
void debug_log_write(const char *hypothesis_id, const char *location, const char *message, const char *data);


#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BOARD_H__ */

