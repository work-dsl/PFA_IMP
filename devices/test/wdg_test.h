/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : wdg_test.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-XX
 * @brief     : 看门狗驱动逻辑测试
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.添加看门狗框架与接口逻辑测试
 *
 *******************************************************************************
 */
#ifndef __WDG_TEST_H__
#define __WDG_TEST_H__

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported types ------------------------------------------------------------*/
/**
 * @brief 看门狗测试结果结构体
 */
typedef struct {
    uint32_t total_tests;   /**< 总用例数 */
    uint32_t passed_tests;  /**< 通过数 */
    uint32_t failed_tests;  /**< 失败数 */
} wdg_test_result_t;

/* Exported functions --------------------------------------------------------*/
int wdg_test_run_all(wdg_test_result_t *result);

int wdg_test_register_device(void);

int wdg_test_find(void);

int wdg_test_start(void);

int wdg_test_stop(void);

int wdg_test_feed(void);

int wdg_test_set_timeout(void);

int wdg_test_set_pretimeout(void);

int wdg_test_get_timeout(void);

int wdg_test_get_state(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __WDG_TEST_H__ */
