/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : major_logic.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 应用主逻辑协调器实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "major_logic.h"
#include <stdint.h>
#include <string.h>
#include "safety.h"
#include "data_mgmt.h"
#include "cmd_handler.h"
#include "custom_slave.h"

#define  LOG_TAG             "major_logic"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

#define RESET_DELAY_MS  (100U)  /**< 复位延时时间（毫秒） */

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/**
 * @brief 系统复位请求标志
 */
static volatile uint8_t g_reset_requested = 0U;

/**
 * @brief 复位请求时间戳
 */
static uint32_t g_reset_request_tick = 0U;

/* Private function prototypes -----------------------------------------------*/

static uint32_t get_tick(void);

/* Exported variables  -------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化主逻辑协调器
 * @param  None
 * @retval None
 * @details  协调各模块的初始化和设置模块间的回调
 */
void major_logic_init(void)
{
    int32_t ret;

    /* 初始化数据管理模块 */
    data_mgmt_init();

    /* 初始化状态 */
    g_reset_requested = 0U;
    g_reset_request_tick = 0U;

    LOG_D("Major logic initialized");
}

/**
 * @brief  主逻辑协调器任务
 * @param  None
 * @retval None
 * @details  定期调用，处理模块间的协调和状态监测
 */
void major_logic_task(void)
{
    uint32_t current_tick;

    /* 处理系统复位请求 */
    if (g_reset_requested) {
        current_tick = get_tick();
        if ((current_tick - g_reset_request_tick) >= RESET_DELAY_MS) {
            /* 执行软件复位 */
            safety_perform_software_reset();
        }
    }
}

/**
 * @brief  请求系统复位
 * @param  None
 * @retval None
 * @details  设置复位请求标志，延时后执行复位
 */
void major_logic_request_reset(void)
{
    if (!g_reset_requested) {
        g_reset_requested = 1U;
        g_reset_request_tick = get_tick();
        LOG_I("System reset requested, will execute in %d ms", RESET_DELAY_MS);
    }
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  获取系统时间戳
 * @param  None
 * @retval 系统时间戳（毫秒）
 */
static uint32_t get_tick(void)
{
    extern uint32_t HAL_GetTick(void);
    return HAL_GetTick();
}
