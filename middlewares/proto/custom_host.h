/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : custom_host.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-01-30
 * @brief     : 自定义协议主机接口
 * @attention : 使用前需要先调用 host_init() 进行初始化
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现主机初始化、命令发送、应答处理功能 2.等待握手时主动下发 0x01，并接受从机握手上报 3.支持超时重传机制 4.支持异步回调机制
 *
 *******************************************************************************
 */

#ifndef CUSTOM_HOST_H
#define CUSTOM_HOST_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported types ------------------------------------------------------------*/

/**
 * @brief 从机信息结构体
 */
typedef struct {
    char sw_version[64];      /**< 软件版本信息（ASCII字符串） */
    char hw_version[64];      /**< 硬件版本信息（ASCII字符串） */
    char sn_number[64];       /**< 序列号信息（ASCII字符串） */
    uint8_t info_valid;       /**< 信息是否有效（1=有效，0=无效） */
} slave_info_t;

/**
 * @brief 主机状态枚举
 */
typedef enum {
    HOST_STATE_WAIT_HANDSHAKE = 0,      /**< 等待握手（周期主动发 0x01，并接受从机握手上报） */
    HOST_STATE_HANDSHAKE_PENDING,      /**< 握手待应答状态（已发送握手命令，等待从机应答） */
    HOST_STATE_QUERY_INFO,             /**< 查询从机信息状态（握手成功后自动查询通用信息） */
    HOST_STATE_ACTIVE                   /**< 活动状态（已握手完成，信息查询完成，可以正常通信） */
} host_state_t;

/**
 * @brief 主机实例句柄（不透明指针）
 */
typedef struct host_inst_s *host_handle_t;

/**
 * @brief 命令应答回调函数类型
 * @param cmd 命令码
 * @param ack 应答码
 * @param data 应答数据指针（可为NULL）
 * @param len 应答数据长度
 */
typedef void (*host_cmd_callback_t)(uint8_t cmd, uint8_t ack, const uint8_t *data, uint16_t len);

/**
 * @brief 从机主动上传回调函数类型
 * @param cmd 上传命令码
 * @param data 上传数据指针（可为NULL）
 * @param len 上传数据长度
 */
typedef void (*host_upload_callback_t)(uint8_t cmd, const uint8_t *data, uint16_t len);

/**
 * @brief 从机异常复位回调（检测到 ACTIVE/QUERY 态空载荷握手请求时）
 * @param board_addr 从机板卡地址
 * @note 主机已清除 pending 与命令队列，随后会重新握手；业务清理在此回调中完成
 */
typedef void (*host_slave_reset_callback_t)(uint8_t board_addr);

/**
 * @brief 主机进入 ACTIVE 回调（信息查询完成）
 * @param board_addr 从机板卡地址
 * @note 可用于复位恢复后重发业务命令（如 0x31/0x32）
 */
typedef void (*host_active_callback_t)(uint8_t board_addr);

/**
 * @brief 贴靠阻抗采集板通信丢失回调（QUERY/ACTIVE 下 3 s 无任何有效帧）
 * @param board_addr 从机板卡地址
 */
typedef void (*host_liveness_lost_callback_t)(uint8_t board_addr);

/* Exported constants --------------------------------------------------------*/

/**
 * @defgroup 主机专有命令
 * @{
 */

/**
 * @defgroup 本板卡 -> 贴靠阻抗采集板
 * @{
 */
#define HOST_CMD_CTRL_CONTACT_IMP_RELAY     (0x31U)  /**< 控制贴靠阻抗继电器开/关 */
#define HOST_CMD_CTRL_CONTACT_IMP_DETECT    (0x32U)  /**< 控制贴靠阻抗检测启动/停止 */
#define HOST_CMD_REQ_CONTACT_IMP_DATA       (0x33U)  /**< 获取贴靠阻抗数据 */
#define HOST_CMD_SET_CALIBRATION_COEFFICIENT (0x35U) /**< 设置校准系数 */
#define HOST_CMD_GET_CALIBRATION_COEFFICIENT (0x36U) /**< 获取校准系数 */
#define HOST_CMD_CONTACT_IMP_CAL            (0xA0U) /**< 贴靠阻抗校准（仅阻值 2 字节） */
/**
 * @}
 */
 
/**
 * @defgroup 贴靠阻抗采集板 -> 本板卡
 * @{
 */
#define HOST_CMD_UPLOAD_CONTACT_IMP_DATA    (0x34U)  /**< 主动上传贴靠阻抗数据 */
#define HOST_CMD_UPLOAD_CONTACT_IMP_CAL     (0xA1U)  /**< 主动上传贴靠阻抗校准完成 */
/**
 * @}
 */

/**
 * @}
 */

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

host_handle_t host_init(const char *serial_name, uint8_t board_addr, host_upload_callback_t upload_cb);

void host_task(host_handle_t host);

int host_send_cmd(host_handle_t host, uint8_t cmd, const uint8_t *data, uint16_t data_len,
                  host_cmd_callback_t callback);

host_state_t host_get_state(host_handle_t host);

void host_reset(host_handle_t host);

int host_get_slave_info(host_handle_t host, slave_info_t *info);

void host_set_slave_reset_callback(host_handle_t host, host_slave_reset_callback_t cb);

void host_set_active_callback(host_handle_t host, host_active_callback_t cb);
void host_set_liveness_lost_callback(host_handle_t host, host_liveness_lost_callback_t cb);

#ifdef __cplusplus
}
#endif

#endif /* CUSTOM_HOST_H */
