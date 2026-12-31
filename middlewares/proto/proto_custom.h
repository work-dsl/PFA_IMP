/**
  ******************************************************************************
  * @file        : proto_custom.h
  * @author      : ZJY
  * @version     : V1.0
  * @date        : 2025-12-31
  * @brief       : 自定义协议定义
  * @attention   : None
  ******************************************************************************
  * @history     :
  *         V1.0 : 1.定义自定义通信协议格式和相关接口
  *                2.协议格式：FA + LEN(2) + DEV + CMD + MOD + DATA + CRC16(2) + 0x0D
  *                3.支持命令帧和应答帧两种格式
  *                4.应答帧包含应答码字段
  ******************************************************************************
  */
#ifndef __PROTO_CUSTOM_H__
#define __PROTO_CUSTOM_H__

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include <string.h>
#include "proto.h"
#include "crc.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Exported types ------------------------------------------------------------*/

/**
 * @brief ACK响应码枚举
 */
typedef enum {
    ACK_OK                   = 0x00,    /**< 操作成功；长耗时命令已受理 */
    ACK_ERR_UNKNOWN          = 0x01,    /**< 未指定错误 */
    ACK_ERR_LEN              = 0x02,    /**< 数据载荷长度错误 */
    ACK_ERR_INVALID_PARAM    = 0x03,    /**< 数据载荷参数无效 */
    ACK_ERR_UNSUP_CMD        = 0x04,    /**< 不支持的命令操作 */
    ACK_ERR_TIMEOUT          = 0x06,    /**< 仅主机侧本地超时，本板不应答此码 */
    ACK_ERR_NOT_HANDSHAKE    = 0x10,    /**< 未握手拒绝 */
    ACK_ERR_BUSY             = 0x11,    /**< 操作正忙 */
    ACK_ERR_MODE_ABNORMAL    = 0x12,    /**< 模式异常 */
    ACK_ERR_OPERATE_INVALID  = 0x13,    /**< 操作无效 */
    ACK_ERR_MODULE_LOCK      = 0x14,    /**< 模块锁定 */
    ACK_ERR_SYSTEM_LOCK      = 0x15,    /**< 系统锁定 */
    ACK_ERR_OPERATE_ABNORMAL = 0x20,    /**< 操作失败 */
    ACK_ERR_ABORTED          = 0x21,    /**< 已中止 */
} ack_code_t;

/**
 * 贴靠阻抗采集板进行中应答。仅 UART5 主机链路识别，本板不发送。
 */
#define CONTACT_ACK_IN_PROGRESS         (0x80U)

/* Exported constants --------------------------------------------------------*/

#define PROTO_CUSTOM_FRAME_MIN_LEN      (9U)    /**< 自定义协议最小帧长度 */
#define PROTO_CUSTOM_FRAME_MAX_LEN      (64U)   /**< 自定义协议最大帧长度 */

/**
 * @defgroup 地址定义
 * @{
 */
#define PRODUCT_ADDR                        (0x03U) /**< 产品地址（用于区分不同的系列产品） */
#define SELF_BOARD_ADDR                     (0x03U) /**< 自身板卡地址（用于区分同一个产品中的不同板卡） */
#define CONTACT_IMP_BOARD_ADDR              (0x06U) /**< 贴靠阻抗采集板地址，对本板而言该板是从机 */
/**
 * @}
 */

/**
 * @defgroup 通用命令码定义
 * @{
 */
/**
 * @brief 上位机 -> 下位机
 */
#define CMD_HAND_SHAKE                  (0x01U) /**< 握手 */
#define CMD_GET_SOFTWARE_VERSION        (0x02U) /**< 查询软件版本信息 */
#define CMD_SET_HARDWARE_VERSION        (0x03U) /**< 设置硬件版本号信息 */
#define CMD_GET_HARDWARE_VERSION        (0x04U) /**< 查询硬件版本信息 */
#define CMD_SET_SERIAL_NUMBER           (0x05U) /**< 设置序列号信息 */
#define CMD_GET_SERIAL_NUMBER           (0x06U) /**< 查询序列号信息 */
#define CMD_CTRL_SOFT_RESET             (0x07U) /**< 系统复位控制 */
#define CMD_CTRL_SELF_CHECK             (0x08U) /**< 控制系统自检 */
#define CMD_GET_SELF_CHECK_RESULT       (0x09U) /**< 获取系统自检结果 */
#define CMD_SELF_CHECK_UPLOAD           (0x0AU) /**< 系统自检结果上报 */
#define CMD_CTRL_LOW_POWER_MODE         (0x0BU) /**< 设置低功耗模式（本板不支持） */
#define CMD_CTRL_IAP                    (0x0CU) /**< 在线升级（本板不支持） */
#define CMD_GET_IAP_RESULT              (0x0DU) /**< 获取在线升级结果（本板不支持） */
#define CMD_CTRL_UPLOAD_MODE            (0x0FU) /**< 控制上传模式 */

/**
 * @brief 下位机 -> 上位机 / 查询
 */
#define CMD_HEARTBEAT                   (0x10U) /**< 心跳（空载荷） */
#define CMD_FAULT_UPLOAD                (0x11U) /**< 故障上报（1 字节故障码） */
#define CMD_GET_FAULT                   (0x12U) /**< 查询故障状态 */
#define CMD_GENERIC_ACK                 (0x2FU) /**< 通用应答命令（本板不发送） */
/**
 * @}
 */
 
/* Exported variables --------------------------------------------------------*/

/**
 * @brief 自定义协议帧格式描述
 */
extern const proto_cfg_t CUSTOM_FMT;

/* Exported functions --------------------------------------------------------*/

/**
 * @brief 自定义协议 CRC16 校验回调（CRC16-MODBUS）
 * @param buf 待校验数据
 * @param len 数据长度
 * @return CRC16 值
 */
static inline uint32_t custom_crc16_cb(const uint8_t *buf, uint16_t len)
{
    return (uint32_t)crc16_modbus(buf, len);
}

/**
 * @brief 长度字段语义：原始长度即为整帧长度
 * @param frame_so_far 已接收帧头数据（本实现未使用）
 * @param raw_len 长度字段原始值
 * @return 整帧长度
 */
static inline uint16_t custom_len_semantic_total(const uint8_t *frame_so_far,
                                                uint16_t raw_len)
{
    (void)frame_so_far;
    return raw_len;
}

int custom_build_frame(uint8_t *out, uint16_t out_size,
                     uint8_t product, uint8_t cmd, uint8_t board,
                     const uint8_t *data, uint16_t data_len);
                    
int custom_build_response_frame(uint8_t *out, uint16_t out_size,
                               uint8_t product, uint8_t cmd, uint8_t board,
                               uint8_t ack,
                               const uint8_t *data, uint16_t data_len);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __PROTO_CUSTOM_H__ */
