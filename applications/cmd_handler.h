/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : cmd_handler.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 命令处理服务接口
 * @attention : 使用前需要先调用 cmd_handler_init() 进行初始化
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

#ifndef CMD_HANDLER_H
#define CMD_HANDLER_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include "custom_slave.h"

/* Exported types ------------------------------------------------------------*/

/**
 * @brief 命令处理结果结构体
 */
typedef struct {
    uint8_t  ack_code;          /**< 应答码 */
    uint8_t  resp_data[256];    /**< 响应数据缓冲区 */
    uint16_t resp_len;          /**< 响应数据长度 */
} cmd_result_t;

/**
 * @brief 命令处理回调函数类型
 * @param result 命令处理结果指针
 */
typedef void (*cmd_response_cb_t)(uint8_t cmd, const cmd_result_t *result);

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

void cmd_handler_set_response_callback(cmd_response_cb_t cb);
void cmd_handler_notify_pulse_complete(void);

void cmd_handle_get_software_version(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_set_hardware_version(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_hardware_version(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_set_serial_number(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_serial_number(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_soft_reset(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_self_check(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_self_check_result(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_low_power_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_iap(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_iap_result(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_upload_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_fault(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_status_upload(const uint8_t *payload, uint16_t len, cmd_result_t *result);

void cmd_handle_select_catheter(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_catheter_info(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_set_work_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_work_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_port_ctrl(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_elec_bitmap(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_set_pair_cycle(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_loop_imp_data(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_contact_imp_data(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_ctrl_self_check_relay(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_neg_pad_state(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_imp_cal_session(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_set_imp_cal_value(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_ctrl_imp_cal(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_imp_cal_result(const uint8_t *payload, uint16_t len, cmd_result_t *result);
void cmd_handle_get_imp_cal_status(const uint8_t *payload, uint16_t len, cmd_result_t *result);

void cmd_handler_calibration_task(void);
void cmd_handler_on_host_reshake(void);

uint8_t cmd_get_loop_imp_upload_enable(void);
uint8_t cmd_cal_is_busy(void);
uint8_t cmd_loop_sample_ready(void);
uint8_t cmd_contact_sample_ready(void);

void cmd_set_loop_imp_upload_enable(uint8_t enable);

#ifdef __cplusplus
}
#endif

#endif /* CMD_HANDLER_H */

