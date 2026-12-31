/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : stimer.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-06-01
 * @brief     : 裸机软件定时器实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "stimer.h"
#include "errno-base.h"
#include <string.h>
#include <stdlib.h>
#include "sort_algo.h"
#include "types.h"

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
LIST_HEAD(stimer_list);  /* 定时器链表头 */
static STIMER_GET_TICK_FUNC_T stimer_tick_func = NULL; /* 获取系统节拍的函数指针 */
static uint32_t last_service_time = 0;  /* 上次服务时刻，用于漂移补偿 */
static uint32_t accumulated_drift = 0;  /* 累计时间漂移（节拍） */

/* Exported variables -------------------------------------------------------*/
/* Private function prototypes -----------------------------------------------*/
static int stimer_compare_func(const void *node1, const void *node2);
static uint32_t stimer_get_tick_internal(void);

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  初始化软件定时器模块
 * @param  get_tick_func 获取系统节拍的函数指针
 * @retval 成功返回 0，失败返回 -1
 */
int stimer_init(STIMER_GET_TICK_FUNC_T get_tick_func)
{
    int ret = 0;
    list_node_init(&stimer_list);

    /* 初始化节拍函数 */
    if (get_tick_func != NULL) {
        stimer_tick_func = get_tick_func;
    } else {
        ret = -EINVAL;
    }

    return ret;
}

/**
 * @brief  创建软件定时器
 * @param  timer 定时器句柄
 * @param  period 定时周期
 * @param  auto_reload 是否自动重装载
 * @param  callback 回调函数
 * @param  callback_arg 传给回调函数的参数
 * @retval 成功返回 0，失败返回 -EINVAL
 */
int stimer_create(stimer_t* timer, uint32_t period, uint8_t auto_reload, void (*callback)(void*), void *callback_arg)
{
    /* 参数检查 */
    if (timer == NULL || callback == NULL) {
        return -EINVAL;
    }

    /* 初始化定时器参数 */
    timer->period = period;
    timer->expire_time = 0;             /* 启动时再设置 */
    timer->auto_reload = auto_reload;
    timer->active = 0;
    timer->callback = callback;
    timer->callback_arg = callback_arg;
    list_node_init(&timer->node);

    return 0;
}

/**
 * @brief  删除软件定时器
 * @param  timer 定时器句柄
 * @retval None
 */
void stimer_delete(stimer_t* timer)
{
    /* 参数检查 */
    if (timer == NULL)
        return;

    /* 从链表移除 */
    if (!list_empty(&stimer_list) && !list_empty(&timer->node)) {
        list_del(&timer->node);
    }
}

/**
 * @brief  启动软件定时器
 * @param  timer 定时器句柄
 * @retval 成功返回 0，失败返回 -EINVAL
 */
int stimer_start(stimer_t* timer)
{
    /* 参数检查 */
    if (timer == NULL)
        return -EINVAL;

    /* 若已在链表中则先移除 */
    if (!list_empty(&timer->node)) {
        list_del(&timer->node);
    }

    /* 激活定时器并设置到期时刻 */
    timer->active = 1;
    timer->expire_time = stimer_get_tick_internal() + timer->period;

    /* 按到期时刻插入有序链表 */
    sorted_insert_list(&stimer_list, &timer->node, stimer_compare_func);

    return 0;
}

/**
 * @brief  停止软件定时器
 * @param  timer 定时器句柄
 * @retval 成功返回 0，失败返回 -EINVAL
 */
int stimer_stop(stimer_t* timer)
{
    /* 参数检查 */
    if (timer == NULL)
        return -EINVAL;

    /* 停止定时器 */
    timer->active = 0;

    /* 从链表移除 */
    if (!list_empty(&stimer_list) && !list_empty(&timer->node)) {
        list_del(&timer->node);
    }

    return 0;
}

/**
 * @brief  修改软件定时器周期
 * @param  timer 定时器句柄
 * @param  period 新的定时周期
 * @retval 成功返回 0，失败返回 -EINVAL
 */
int stimer_change_period(stimer_t* timer, uint32_t period)
{
    /* 参数检查 */
    if (timer == NULL)
        return -EINVAL;

    /* 修改周期 */
    timer->period = period;

    /* 若正在运行，则重新计算到期时刻并重新插入 */
    if (timer->active) {
        uint32_t current_tick = stimer_get_tick_internal();

        /* 从链表移除 */
        if (!list_empty(&timer->node)) {
            list_del(&timer->node);
        }

        /* 更新到期时刻并重新插入 */
        timer->expire_time = current_tick + timer->period;
        sorted_insert_list(&stimer_list, &timer->node, stimer_compare_func);
    }

    return 0;
}

/**
 * @brief  复位软件定时器
 * @param  timer 定时器句柄
 * @retval 成功返回 0，失败返回 -EINVAL
 */
int stimer_reset(stimer_t* timer)
{
    /* 参数检查 */
    if (timer == NULL)
        return -EINVAL;

    /* 复位定时器 */
    if (timer->active) {
        /* 从链表移除 */
        if (!list_empty(&timer->node)) {
            list_del(&timer->node);
        }

        /* 更新到期时刻并重新插入 */
        timer->expire_time = stimer_get_tick_internal() + timer->period;
        sorted_insert_list(&stimer_list, &timer->node, stimer_compare_func);
    }

    return 0;
}

/**
 * @brief  获取软件定时器状态
 * @param  timer 定时器句柄
 * @retval 未运行返回 0，运行中返回 1
 */
int8_t stimer_get_status(stimer_t* timer)
{
    if (timer == NULL)
        return -EINVAL;

    return timer->active;
}

/**
 * @brief  软件定时器服务函数，应在主循环中周期调用
 * @param  None
 * @retval None
 */
void stimer_service(void)
{
    list_t *pos, *next;
    stimer_t *timer;
    uint32_t current_time;
    uint32_t drift;

    /* 链表为空则直接返回 */
    if (list_empty(&stimer_list)) {
        return;
    }

    /* 本次服务只取一次当前时间 */
    current_time = stimer_get_tick_internal();

    /* 计算并补偿时间漂移 */
    if (last_service_time != 0) {
        drift = current_time - last_service_time;
        if (drift > 1) {  /* 超过 1 个节拍 */
            accumulated_drift += (drift - 1);
        }
    }
    last_service_time = current_time;

    /* 遍历链表，检查是否有定时器到期 */
    list_for_each_safe(pos, next, &stimer_list) {
        /* 由链表节点取得定时器 */
        timer = list_entry(pos, stimer_t, node);

        /* 结合累计漂移判断是否到期 */
        if (timer->active && ((current_time + accumulated_drift) >= timer->expire_time)) {
            if (!timer->auto_reload) {
                /* 单次模式 */
                timer->active = 0;
                list_del(pos);

                /* 调用回调函数 */
                if (timer->callback != NULL) {
                    timer->callback(timer->callback_arg);
                }
            } else {
                /* 自动重装载模式 */
                /* 先调用回调函数 */
                if (timer->callback != NULL) {
                    timer->callback(timer->callback_arg);
                }

                /* 从当前位置移除 */
                list_del(pos);

                /* 按漂移补偿更新到期时刻 */
                timer->expire_time = current_time + timer->period;

                /* 重新插入有序链表 */
                sorted_insert_list(&stimer_list, &timer->node, stimer_compare_func);
            }
        } else {
            /* 链表已排序，遇到未到期定时器即可结束 */
            break;
        }
    }

    /* 处理完成后清零累计漂移 */
    accumulated_drift = 0;
}

/**
 * @brief  通过函数指针获取系统节拍
 * @param  None
 * @retval 当前系统时间
 */
static uint32_t stimer_get_tick_internal(void)
{
    /* 节拍函数未初始化则返回 0 */
    if (stimer_tick_func == NULL) {
        return 0; /* 节拍函数未初始化时返回 0 */
    }

    /* 调用节拍函数 */
    return stimer_tick_func();
}

/**
 * @brief  定时器排序比较函数
 * @param  node1 第一个定时器节点
 * @param  node2 第二个定时器节点
 * @retval node1 先到期返回 < 0，相等返回 0，后到期返回 > 0
 */
static int stimer_compare_func(const void *node1, const void *node2)
{
    stimer_t *timer1 = list_entry((list_t *)node1, stimer_t, node);
    stimer_t *timer2 = list_entry((list_t *)node2, stimer_t, node);

    /* 使用安全的比较方法，避免溢出问题 */
    if (timer1->expire_time < timer2->expire_time) {
        return -1;
    } else if (timer1->expire_time > timer2->expire_time) {
        return 1;
    }
    return 0;
}
