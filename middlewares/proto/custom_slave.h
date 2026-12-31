/**
  ******************************************************************************
  * @file        : custom_slave.h
  * @brief       : 自定义协议从机接口
  * @details     本文件定义了自定义协议从机的接口函数。
  *              从机负责接收主机命令、处理命令并回送响应。
  * @attention   使用前需要先调用 slave_proto_init() 进行初始化
  ******************************************************************************
  */

#ifndef CUSTOM_SLAVE_H
#define CUSTOM_SLAVE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/

#include <stdint.h>

/* Exported types ------------------------------------------------------------*/

/**
 * @brief 从机握手状态枚举
 */
typedef enum {
    SLAVE_STATE_WAIT_HANDSHAKE = 0,  /**< 等待握手状态 */
    SLAVE_STATE_ACTIVE,              /**< 活动状态（已握手） */
    SLAVE_STATE_ERROR                /**< 设备级故障（ERROR） */
} slave_state_t;

/* Exported constants --------------------------------------------------------*/

#define HANDSHAKE_INTERVAL_MS               (1000U) /**< 握手间隔：1秒（1Hz） */
#define HEARTBEAT_INTERVAL_MS               (1000U) /**< 心跳间隔：1秒 */

/**
 * @defgroup 从机专有命令
 * @{
 */

/**
 * @defgroup 上位机 -> 本板卡
 * @{
 */
#define SLAVE_CMD_SELECT_CATHETER           (0x30U)  /**< 组态预设 */
#define SLAVE_CMD_GET_CATHETER_INFO         (0x31U)  /**< 获取导管信息 */
#define SLAVE_CMD_SET_WORK_MODE             (0x32U)  /**< 设置工作模式 */
#define SLAVE_CMD_GET_WORK_MODE             (0x33U)  /**< 获取工作模式 */
#define SLAVE_CMD_PORT_CTRL                 (0x34U)  /**< 设置电极位图 */
#define SLAVE_CMD_GET_ELEC_BITMAP           (0x35U)  /**< 获取电极位图 */
#define SLAVE_CMD_GET_LOOP_IMP_DATA         (0x36U)  /**< 获取回路阻抗数据 */
#define SLAVE_CMD_UPLOAD_LOOP_IMP_DATA      (0x37U)  /**< 主动上传回路阻抗数据（200 ms） */
#define SLAVE_CMD_GET_CONTACT_IMP_DATA      (0x38U)  /**< 获取贴靠阻抗数据 */
#define SLAVE_CMD_UPLOAD_CONTACT_IMP_DATA   (0x39U)  /**< 主动上传贴靠阻抗数据（200 ms） */
#define SLAVE_CMD_CTRL_SELF_CHECK_RELAY     (0x40U)  /**< 控制自检继电器 */
#define SLAVE_CMD_GET_NEG_PAD_STATE         (0x41U)  /**< 获取负极板贴靠 */
#define SLAVE_CMD_UPLOAD_NEG_PAD_STATE      (0x42U)  /**< 主动上传负极板贴靠（300 ms） */
#define SLAVE_CMD_SET_PAIR_CYCLE            (0x43U)  /**< 设置杆对循环放电使能 */
#define SLAVE_CMD_IMP_CAL_SESSION           (0x50U)  /**< 进入/退出校准会话 */
#define SLAVE_CMD_SET_IMP_CAL_VALUE         (0x51U)  /**< 设置校准阻抗 */
#define SLAVE_CMD_CTRL_IMP_CAL              (0x52U)  /**< 启动或停止校准 */
#define SLAVE_CMD_GET_IMP_CAL_RESULT        (0x53U)  /**< 获取最近一次校准结果 */
#define SLAVE_CMD_UPLOAD_IMP_CAL_STATUS     (0x54U)  /**< 主动上报校准结果 */
#define SLAVE_CMD_GET_IMP_CAL_STATUS        (0x55U)  /**< 获取参数存储中的校准状态 */
/**
 * @}
 */

/**
 * @}
 */

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

int  slave_proto_init(void);
void slave_proto_task(void);
void slave_process_frame(const uint8_t *frame, uint16_t len);
slave_state_t slave_get_state(void);
void slave_enter_error_state(void);
void slave_leave_error_state(void);
int slave_send_upload_frame(uint8_t cmd, const uint8_t *data, uint16_t data_len);

/**
 * @brief 异步发送应答帧（用于耗时命令完成后的最终应答）
 * @param cmd 命令码
 * @param ack_code 应答码
 * @param data 应答数据指针（可为NULL）
 * @param data_len 应答数据长度
 * @retval 0 成功
 * @retval -1 失败
 * @details 供命令处理层在后台任务中补发应答帧。
 */
int slave_send_response_async(uint8_t cmd, uint8_t ack_code,
                              const uint8_t *data, uint16_t data_len);

#ifdef __cplusplus
}
#endif

#endif /* CUSTOM_SLAVE_H */