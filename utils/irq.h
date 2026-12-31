/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : irq.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-01
 * @brief     : 中断开关与临界区接口
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 中断开关与临界区接口
 *
 *******************************************************************************
 */
#ifndef __IRQ_H__
#define __IRQ_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported define -----------------------------------------------------------*/

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/
void     interrupt_enter(void);
void     interrupt_leave(void);
uint8_t  interrupt_get_nest(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __IRQ_H__ */

