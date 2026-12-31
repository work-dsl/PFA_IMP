/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : stimer.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-06-01
 * @brief     : 裸机软件定时器接口
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

#ifndef __STIMER_H__
#define __STIMER_H__

#include <stdint.h>
#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "my_list.h"

/* Exported define -----------------------------------------------------------*/
#define STIMER_AUTO_RELOAD      1  /**< 到期后自动重装载 */
#define STIMER_ONE_SHOT         0  /**< 单次定时，到期后停止 */

/* Exported typedef ----------------------------------------------------------*/
/**
 * @brief 软件定时器结构体
 */
typedef struct {
    uint32_t    period;            /**< 定时周期 */
    uint32_t    expire_time;       /**< 到期时刻 */
    uint8_t     auto_reload;        /**< 自动重装载标志 */
    uint8_t     active;             /**< 是否处于运行状态 */
    void        (*callback)(void*);    /**< 到期回调函数 */
    void        *callback_arg;         /**< 回调函数参数 */
    list_t     node;               /**< 挂入定时器链表的节点 */
} stimer_t;

/**
 * @brief 获取系统时间的函数指针类型
 */
typedef uint32_t (*STIMER_GET_TICK_FUNC_T)(void);

/* Exported macro ------------------------------------------------------------*/
/* Exported variables -------------------------------------------------------*/
/* Exported functions --------------------------------------------------------*/
int     stimer_init         (STIMER_GET_TICK_FUNC_T get_tick_func);

int     stimer_create       (stimer_t* timer,
                             uint32_t period,
                             uint8_t auto_reload,
                             void (*callback)(void*),
                             void *callback_arg);

void    stimer_delete       (stimer_t* timer);
int     stimer_start        (stimer_t* timer);
int     stimer_stop         (stimer_t* timer);
int     stimer_change_period(stimer_t* timer, uint32_t period);
int     stimer_reset        (stimer_t* timer);
int8_t  stimer_get_status   (stimer_t* timer);
void    stimer_service      (void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __STIMER_H__ */
