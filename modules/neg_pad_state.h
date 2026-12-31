/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : neg_pad_state.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-06-16
 * @brief     : 负极板贴靠状态管理接口
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.新增负极板状态管理模块
 *       V1.3 : 1.增加状态变化确认滤波任务
 *
 *******************************************************************************
 */
#ifndef __NEG_PAD_STATE_H__
#define __NEG_PAD_STATE_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "bsp_adc.h"

/* Exported types ------------------------------------------------------------*/
/* 负极板贴靠档位：低电压对应贴靠良好，高电压对应未贴靠 */
typedef enum {
    NEG_PAD_CONTACT_NONE = 0U,   /**< 未贴靠（检测电压偏高） */
    NEG_PAD_CONTACT_MEDIUM = 1U, /**< 预留档位，当前检测未使用 */
    NEG_PAD_CONTACT_GOOD = 2U    /**< 贴靠良好（检测电压偏低） */
} neg_pad_contact_state_t;

/* 中性电极检测校准状态，供上层轮询 */
#define NEG_PAD_CAL_STATE_IDLE      (0U)  /**< 空闲 */
#define NEG_PAD_CAL_STATE_RUNNING   (1U)  /**< 正在采集开路样本 */
#define NEG_PAD_CAL_STATE_DONE      (2U)  /**< 校准完成并已写入 Flash */
#define NEG_PAD_CAL_STATE_ERROR     (3U)  /**< 开路电压过低或上限越界 */

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
void neg_pad_state_init(void);
void neg_pad_state_enable(void);
void neg_pad_state_disable(void);
void neg_pad_state_task(void);
void neg_pad_state_handle_awd_callback(ADC_HandleTypeDef *hadc);
void neg_pad_state_get_current(uint8_t *ch0_state, uint8_t *ch1_state);
uint8_t neg_pad_state_fetch_change(uint8_t *ch0_state, uint8_t *ch1_state);

int neg_pad_start_calibration(void);
void neg_pad_abort_calibration(void);
uint8_t neg_pad_get_calibration_state(void);
void neg_pad_clear_calibration_state(void);
void neg_pad_calibration_task(void);
uint8_t neg_pad_is_calibrated(void);
uint8_t neg_pad_is_contact_calibrated(void);
void neg_pad_mark_contact_calibrated(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __NEG_PAD_STATE_H__ */
