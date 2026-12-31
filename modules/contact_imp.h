/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : contact_imp.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2024-12-XX
 * @brief     : 贴靠检测板应用层接口
 * @attention : 使用前需要先调用 contact_imp_init() 进行初始化。
 *                   CONTACT_BOARD_STUB=1 时为单板测试桩，host 可为 NULL。
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现贴靠检测板应用层接口 2.封装继电器控制、检测控制、数据获取功能
 *       V1.1 : 1.贴靠校准改为 0xA0 下发 / 0xA1 完成上传
 *       V1.2 : 1.CONTACT_BOARD_STUB 单板测试桩
 *
 *******************************************************************************
 */

#ifndef CONTACT_IMP_APP_H
#define CONTACT_IMP_APP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "custom_host.h"

/* Exported types ------------------------------------------------------------*/

/**
 * @brief 贴靠阻抗数据回调函数类型
 * @param data 阻抗数据指针
 * @param len 数据长度
 */
typedef void (*contact_imp_data_callback_t)(const uint8_t *data, uint16_t len);

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

int contact_imp_init(host_handle_t host);

int contact_imp_ctrl_relay(uint8_t state);

int contact_imp_ctrl_detect(uint8_t state);

int contact_imp_get_data(contact_imp_data_callback_t callback);

void contact_imp_set_data_callback(contact_imp_data_callback_t callback);

void contact_imp_store_upload_data(const uint8_t *data, uint16_t len);

void contact_imp_get_data_for_upload(uint8_t *buf, uint16_t buf_size);

int contact_imp_send_calibration(uint16_t cal_value);

void contact_imp_handle_cal_upload(const uint8_t *data, uint16_t len);

uint8_t contact_imp_get_cal_ack(void);

void contact_imp_clear_cal_ack(void);

void contact_imp_clear_data(void);

void contact_imp_on_board_reset(void);

void contact_imp_on_host_active(void);

#ifdef __cplusplus
}
#endif

#endif /* CONTACT_IMP_APP_H */
