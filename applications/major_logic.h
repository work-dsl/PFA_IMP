/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : major_logic.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 应用主逻辑协调器接口
 * @attention : 使用前需要先调用 major_logic_init() 进行初始化
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

#ifndef MAJOR_LOGIC_H
#define MAJOR_LOGIC_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported types ------------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

void major_logic_init(void);
void major_logic_task(void);
void major_logic_request_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* MAJOR_LOGIC_H */

