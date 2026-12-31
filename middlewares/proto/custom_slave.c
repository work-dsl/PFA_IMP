/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : custom_slave.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 自定义协议从机实现
 * @attention : 使用前需要先调用 slave_proto_init() 进行初始化
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "custom_slave.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "proto.h"
#include "proto_custom.h"
#include "kfifo.h"
#include "serial.h"
#include "errno-base.h"
#include "cmd_handler.h"
#include "fault.h"

#define  LOG_TAG             "custom_slave"
#define  LOG_LVL             LOG_LVL_INFO
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

static serial_t *port;                                  /**< 串口设备指针 */
static proto_t g_slave_proto;                           /**< 协议解析器实例 */
static uint8_t g_slave_rx_buf[PROTO_CUSTOM_FRAME_MAX_LEN];  /**< 解析器内部组包用的临时buffer */
static uint8_t g_slave_valid_fifo_buf[8U * PROTO_CUSTOM_FRAME_MAX_LEN];   /**< 有效数据队列缓冲区 */
static kfifo_t g_slave_valid_fifo;                      /**< 有效数据输出队列 */
static volatile slave_state_t g_slave_state = SLAVE_STATE_WAIT_HANDSHAKE; /**< 从机当前状态 */
static uint32_t g_last_handshake_tick = 0U;             /**< 上次发送握手请求的时间戳 */
static uint32_t g_last_heartbeat_tick = 0U;             /**< 上次发送心跳的时间戳 */

/* Private function prototypes -----------------------------------------------*/
static void slave_broadcast_handshake_request(void);
static void slave_process_handshake(void);
static void slave_process_heartbeat(void);
static uint8_t slave_cmd_allowed_in_error(uint8_t cmd);
static inline int slave_build_frame(uint8_t *out, uint16_t out_size,
                                    uint8_t cmd, const uint8_t *data,
                                    uint16_t data_len);
static void slave_proto_error_callback(void *inst, proto_err_t err);
static void slave_cmd_response_callback(uint8_t cmd, const cmd_result_t *result);
static inline int slave_build_response_frame(uint8_t *out, uint16_t out_size,
                                             uint8_t cmd, uint8_t ack,
                                             const uint8_t *data,
                                             uint16_t data_len);
static void slave_send_response_frame(uint8_t cmd, const cmd_result_t *result);

/* Exported variables  -------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
extern uint32_t HAL_GetTick(void);

/**
 * @brief  初始化从机协议解析器
 * @param  None
 * @retval 0 成功
 * @retval <0 失败（错误码）
 * @details  初始化串口设备、协议解析器和相关回调函数
 */
int slave_proto_init(void)
{
    int ret;

    port = serial_find("uart5");
    if (port == NULL) {
        LOG_E("Failed to find uart\r\n");
        return -ENODEV;
    }

    /* 初始化串口设备 */
    ret = serial_open(port);
    if (ret != 0) {
        LOG_E("Failed to initialize uart: %d\r\n", ret);
        return ret;
    }

    /* 初始化命令处理服务 */
    cmd_handler_set_response_callback(slave_cmd_response_callback);

    /* 初始化有效数据输出队列 */
    ret = kfifo_init(&g_slave_valid_fifo,
                      g_slave_valid_fifo_buf,
                     (unsigned int)sizeof(g_slave_valid_fifo_buf),
                      1U);  /* 元素大小为1字节 */
    if (ret != 0) {
        LOG_E("Failed to initialize frame queue: %d\r\n", ret);
        return ret;
    }

    /* 初始化协议解析器（使用队列模式） */
    ret = proto_init(&g_slave_proto,
                     &CUSTOM_FMT,
                     g_slave_rx_buf,
                     (uint16_t)sizeof(g_slave_rx_buf),
                     &g_slave_valid_fifo,
                     slave_proto_error_callback);
    if (ret != 0) {
        LOG_E("Failed to initialize proto: %d\r\n", ret);
        return ret;
    }

    /* 设置时间戳回调函数，启用超时检测 */
    proto_set_tick_cb(&g_slave_proto, HAL_GetTick);
    return 0;
}

/**
 * @brief  轮询从机协议解析器
 * @param  None
 * @retval None
 * @details  从串口FIFO中读取数据并送入协议解析器处理。
 * 从帧队列中读取完整帧并处理。
 * 建议在主循环或任务中定期调用此函数。
 */
void slave_proto_task(void)
{
    uint8_t frame_buf[PROTO_CUSTOM_FRAME_MAX_LEN];
    unsigned int frame_len;

    if (port != NULL) {
        (void)proto_poll(&g_slave_proto, &port->rx_fifo);
    }

    /* 从输出队列按帧读取并处理（FIFO 格式：2 字节记录长度前缀(小端) + payload，由 proto 校验后写入） */
    while (kfifo_len(&g_slave_valid_fifo) >= 2U) {
        unsigned int avail = kfifo_len(&g_slave_valid_fifo);
        uint16_t record_len;

        if (kfifo_out_peek(&g_slave_valid_fifo, frame_buf, 2U) != 2U) {
            break;
        }
        record_len = (uint16_t)((uint16_t)frame_buf[0] | ((uint16_t)frame_buf[1] << 8U));
        if ((record_len < 5U) || (record_len > (PROTO_CUSTOM_FRAME_MAX_LEN - 4U))) {
            (void)kfifo_out(&g_slave_valid_fifo, frame_buf, 1U);
            continue;
        }
        if (avail < (unsigned int)(2U + record_len)) {
            break;
        }
        (void)kfifo_out(&g_slave_valid_fifo, frame_buf, 2U);
        frame_len = kfifo_out(&g_slave_valid_fifo, frame_buf, (unsigned int)record_len);
        if (frame_len == (unsigned int)record_len) {
            slave_process_frame(frame_buf, (uint16_t)frame_len);
        }
    }

    /* 处理握手与心跳 */
    slave_process_handshake();
    slave_process_heartbeat();
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  协议解析器错误回调函数
 * @param  inst 协议解析器实例指针（void *类型，需转换为proto_t *）
 * @param  err 错误码（proto_err_t）
 * @retval None
 * @details  当协议解析器检测到帧解析错误时调用此函数，发送错误应答帧
 */
static void slave_proto_error_callback(void *inst, proto_err_t err)
{
    (void)inst;

    /* CRC、帧尾、长度等坏帧丢弃，不应答，也不使用 0x2F */
    LOG_W("Drop bad frame: err=%d", (int)err);
}

/**
 * @brief  处理接收到的帧
 * @param  frame 接收到的payload数据（已去除帧头、校验码、帧尾）
 * @param  len payload长度
 * @retval None
 * @details  解析帧内容，过滤产品地址和模块地址，并根据命令码分发处理
 */
void slave_process_frame(const uint8_t *frame, uint16_t len)
{
    /* frame结构（payload，已去除帧头、校验码、帧尾）：
    * [0..1]  = LEN（长度字段，小端）
    * [2]     = PRODUCT（产品地址，PRODUCT_ADDR）
    * [3]     = CMD（命令码）
    * [4]     = BOARD（板卡地址，BOARD_ADDR）
    * [5..]   = DATA（数据载荷，如果有）
    */
    /* 最小payload长度：LEN(2) + PRODUCT(1) + CMD(1) + BOARD(1) = 5字节 */
    if (len < 5U) {
        LOG_W("Frame too short: %d", (int)len);
        return;
    }

    uint8_t product = frame[2]; /* 产品地址 */
    uint8_t cmd = frame[3];
    uint8_t mod = frame[4];     /* 板卡地址 */

    /* 地址不匹配：丢弃，不应答 */
    if (product != PRODUCT_ADDR) {
        LOG_W("Product address mismatch: expected=0x%02X, got=0x%02X",
              PRODUCT_ADDR, product);
        return;
    }

    if (mod != SELF_BOARD_ADDR) {
        LOG_W("Board address mismatch: expected=0x%02X, got=0x%02X",
              SELF_BOARD_ADDR, mod);
        return;
    }

    /* 计算数据载荷长度 = payload总长 - 固定5字节（LEN+PRODUCT+CMD+BOARD） */
    uint16_t payload_len = (uint16_t)(len - 5U);
    const uint8_t *payload = &frame[5];

    /* 未握手时除握手外一律应答 0x10 */
    if ((g_slave_state == SLAVE_STATE_WAIT_HANDSHAKE) && (cmd != CMD_HAND_SHAKE)) {
        cmd_result_t deny;
        deny.ack_code = ACK_ERR_NOT_HANDSHAKE;
        deny.resp_len = 0U;
        slave_send_response_frame(cmd, &deny);
        LOG_W("Not handshaked, reject cmd=0x%02X", cmd);
        /* 中控多半还停在复位前的会话里。先应答 0x10，再立刻补一帧 0x01，
         * 不等 1 秒周期，避免中控在重试耗尽后不再听握手上报。 */
        slave_broadcast_handshake_request();
        g_last_handshake_tick = HAL_GetTick();
        return;
    }

    /* ERROR：仅允许握手、只读查询、复位与故障查询 */
    if ((g_slave_state == SLAVE_STATE_ERROR) &&
        (slave_cmd_allowed_in_error(cmd) == 0U)) {
        cmd_result_t deny;
        deny.ack_code = ACK_ERR_SYSTEM_LOCK;
        deny.resp_len = 0U;
        slave_send_response_frame(cmd, &deny);
        LOG_W("Reject cmd=0x%02X in ERROR, fault=0x%02X",
              cmd, (unsigned)fault_get());
        return;
    }

    /* 根据命令类型处理 */
    cmd_result_t result;

    /* 初始化结果 */
    result.ack_code = ACK_OK;
    result.resp_len = 0;

    switch (cmd) {
    case CMD_HAND_SHAKE:
        if (payload_len != 0U) {
            result.ack_code = ACK_ERR_LEN;
            result.resp_len = 0U;
            slave_send_response_frame(CMD_HAND_SHAKE, &result);
            break;
        }
        if (g_slave_state == SLAVE_STATE_WAIT_HANDSHAKE) {
            if (fault_get() != FAULT_CODE_NONE) {
                g_slave_state = SLAVE_STATE_ERROR;
                LOG_I("Handshake completed! Enter ERROR state");
            } else {
                g_slave_state = SLAVE_STATE_ACTIVE;
                LOG_I("Handshake completed! Enter ACTIVE state");
            }
            g_last_heartbeat_tick = HAL_GetTick();
            slave_send_response_frame(CMD_HAND_SHAKE, &result);
            fault_on_host_session_ready();
            break;
        } else {
            if (g_slave_state == SLAVE_STATE_ACTIVE) {
                cmd_handler_on_host_reshake();
            }
            LOG_D("Handshake query in state=%d", (int)g_slave_state);
        }

        slave_send_response_frame(CMD_HAND_SHAKE, &result);
        break;
    case CMD_GET_SOFTWARE_VERSION:
        cmd_handle_get_software_version(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_SOFTWARE_VERSION, &result);
        break;
    case CMD_SET_HARDWARE_VERSION:
        cmd_handle_set_hardware_version(payload, payload_len, &result);
        slave_send_response_frame(CMD_SET_HARDWARE_VERSION, &result);
        break;
    case CMD_GET_HARDWARE_VERSION:
        cmd_handle_get_hardware_version(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_HARDWARE_VERSION, &result);
        break;
    case CMD_SET_SERIAL_NUMBER:
        cmd_handle_set_serial_number(payload, payload_len, &result);
        slave_send_response_frame(CMD_SET_SERIAL_NUMBER, &result);
        break;
    case CMD_GET_SERIAL_NUMBER:
        cmd_handle_get_serial_number(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_SERIAL_NUMBER, &result);
        break;
    case CMD_CTRL_SOFT_RESET:
        cmd_handle_soft_reset(payload, payload_len, &result);
        slave_send_response_frame(CMD_CTRL_SOFT_RESET, &result);
        break;
    case CMD_CTRL_SELF_CHECK:
        cmd_handle_self_check(payload, payload_len, &result);
        slave_send_response_frame(CMD_CTRL_SELF_CHECK, &result);
        break;
    case CMD_GET_SELF_CHECK_RESULT:
        cmd_handle_get_self_check_result(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_SELF_CHECK_RESULT, &result);
        break;
    case CMD_CTRL_LOW_POWER_MODE:
        cmd_handle_low_power_mode(payload, payload_len, &result);
        slave_send_response_frame(CMD_CTRL_LOW_POWER_MODE, &result);
        break;
    case CMD_CTRL_IAP:
        cmd_handle_iap(payload, payload_len, &result);
        slave_send_response_frame(CMD_CTRL_IAP, &result);
        break;
    case CMD_GET_IAP_RESULT:
        cmd_handle_get_iap_result(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_IAP_RESULT, &result);
        break;
    case CMD_CTRL_UPLOAD_MODE:
        cmd_handle_upload_mode(payload, payload_len, &result);
        slave_send_response_frame(CMD_CTRL_UPLOAD_MODE, &result);
        break;
    case CMD_GET_FAULT:
        cmd_handle_get_fault(payload, payload_len, &result);
        slave_send_response_frame(CMD_GET_FAULT, &result);
        break;
    /* 专有命令 */
    case SLAVE_CMD_SELECT_CATHETER:
        cmd_handle_select_catheter(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_SELECT_CATHETER, &result);
        break;
    case SLAVE_CMD_GET_CATHETER_INFO:
        cmd_handle_get_catheter_info(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_CATHETER_INFO, &result);
        break;
    case SLAVE_CMD_SET_WORK_MODE:
        cmd_handle_set_work_mode(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_SET_WORK_MODE, &result);
        break;
    case SLAVE_CMD_GET_WORK_MODE:
        cmd_handle_get_work_mode(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_WORK_MODE, &result);
        break;
    case SLAVE_CMD_PORT_CTRL:
        cmd_handle_port_ctrl(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_PORT_CTRL, &result);
        break;
    case SLAVE_CMD_GET_ELEC_BITMAP:
        cmd_handle_get_elec_bitmap(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_ELEC_BITMAP, &result);
        break;
    case SLAVE_CMD_GET_LOOP_IMP_DATA:
        cmd_handle_get_loop_imp_data(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_LOOP_IMP_DATA, &result);
        break;
    case SLAVE_CMD_SET_PAIR_CYCLE:
        cmd_handle_set_pair_cycle(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_SET_PAIR_CYCLE, &result);
        break;
    case SLAVE_CMD_GET_CONTACT_IMP_DATA:
        cmd_handle_get_contact_imp_data(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_CONTACT_IMP_DATA, &result);
        break;
    case SLAVE_CMD_CTRL_SELF_CHECK_RELAY:
        cmd_handle_ctrl_self_check_relay(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_CTRL_SELF_CHECK_RELAY, &result);
        break;
    case SLAVE_CMD_IMP_CAL_SESSION:
        cmd_handle_imp_cal_session(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_IMP_CAL_SESSION, &result);
        break;
    case SLAVE_CMD_SET_IMP_CAL_VALUE:
        cmd_handle_set_imp_cal_value(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_SET_IMP_CAL_VALUE, &result);
        break;
    case SLAVE_CMD_CTRL_IMP_CAL:
        cmd_handle_ctrl_imp_cal(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_CTRL_IMP_CAL, &result);
        break;
    case SLAVE_CMD_GET_IMP_CAL_RESULT:
        cmd_handle_get_imp_cal_result(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_IMP_CAL_RESULT, &result);
        break;
    case SLAVE_CMD_GET_NEG_PAD_STATE:
        cmd_handle_get_neg_pad_state(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_NEG_PAD_STATE, &result);
        break;
    case SLAVE_CMD_GET_IMP_CAL_STATUS:
        cmd_handle_get_imp_cal_status(payload, payload_len, &result);
        slave_send_response_frame(SLAVE_CMD_GET_IMP_CAL_STATUS, &result);
        break;
    
    default:
        /* 未知命令 */
        if ((g_slave_state == SLAVE_STATE_ACTIVE) ||
            (g_slave_state == SLAVE_STATE_ERROR)) {
            result.ack_code = ACK_ERR_UNSUP_CMD;
            result.resp_len = 0;
            slave_send_response_frame(cmd, &result);
            LOG_W("Unsupported cmd=0x%02X", cmd);
        }
        break;
    }
}

/**
 * @brief  从机专用的命令帧构建函数（用于握手等命令帧）
 * @param  out 输出缓冲区指针
 * @param  out_size 输出缓冲区大小
 * @param  cmd 命令码
 * @param  data 数据载荷指针（可为NULL）
 * @param  data_len 数据载荷长度
 * @retval >=0 构建的帧长度（字节数）
 * @retval -1 失败（缓冲区太小或参数无效）
 */
static inline int slave_build_frame(uint8_t *out, uint16_t out_size,
                                    uint8_t cmd, const uint8_t *data,
                                    uint16_t data_len)
{
    return custom_build_frame(out, out_size,
                             PRODUCT_ADDR,      /* 使用固定产品地址 */
                             cmd,
                             SELF_BOARD_ADDR,        /* 使用固定板卡地址 */
                             data, data_len);
}

/**
 * @brief  从机专用的应答帧构建函数
 * @param  out 输出缓冲区指针
 * @param  out_size 输出缓冲区大小
 * @param  cmd 命令码
 * @param  ack 应答码
 * @param  data 数据载荷指针（可为NULL）
 * @param  data_len 数据载荷长度
 * @retval >=0 构建的帧长度（字节数）
 * @retval -1 失败（缓冲区太小或参数无效）
 */
static inline int slave_build_response_frame(uint8_t *out, uint16_t out_size,
                                             uint8_t cmd, uint8_t ack,
                                             const uint8_t *data,
                                             uint16_t data_len)
{
    return custom_build_response_frame(out, out_size,
                                      PRODUCT_ADDR,     /* 使用固定产品地址 */
                                      cmd,
                                      SELF_BOARD_ADDR,       /* 使用固定板卡地址 */
                                      ack,
                                      data, data_len);
}

/**
 * @brief  构建并发送应答帧
 * @param  cmd 命令码
 * @param  result 命令处理结果
 * @retval None
 * @details  根据命令处理结果构建应答帧并发送
 */
static void slave_send_response_frame(uint8_t cmd, const cmd_result_t *result)
{
    uint8_t frame[512U];
    int flen;

    if (result == NULL) {
        return;
    }

    /* 构建应答帧 */
    flen = slave_build_response_frame(frame, (uint16_t)sizeof(frame),
                                     cmd,
                                     result->ack_code,
                                     result->resp_data,
                                     result->resp_len);

    /* 发送应答帧 */
    if ((flen > 0) && (port != NULL)) {
        (void)serial_write(port, frame, (uint16_t)flen);
    }
}

/**
 * @brief  异步发送应答帧（供耗时命令完成后发送最终应答）
 * @param  cmd 命令码
 * @param  ack_code 应答码
 * @param  data 应答数据指针（可为NULL）
 * @param  data_len 应答数据长度
 * @retval 0 成功
 * @retval -1 失败
 */
int slave_send_response_async(uint8_t cmd, uint8_t ack_code,
                              const uint8_t *data, uint16_t data_len)
{
    uint8_t frame[64U];
    int flen;

    flen = slave_build_response_frame(frame, (uint16_t)sizeof(frame),
                                      cmd, ack_code, data, data_len);
    if ((flen > 0) && (port != NULL)) {
        (void)serial_write(port, frame, (uint16_t)flen);
        LOG_D("Async response: cmd=0x%02X, ack=0x%02X", cmd, ack_code);
        return 0;
    }
    return -1;
}

/**
 * @brief  广播握手请求
 * @param  None
 * @retval None
 * @details  发送握手请求，等待主机响应
 */
static void slave_broadcast_handshake_request(void)
{
    uint8_t frame[32U];
    int flen;

    if (port == NULL) {
        return;
    }

    /* 使用便捷函数发送握手请求 */
    flen = slave_build_frame(frame, (uint16_t)sizeof(frame),
                            CMD_HAND_SHAKE,         /* 握手命令 */
                            NULL,                   /* 无数据 */
                            0U);

    if (flen > 0) {
        (void)serial_write(port, frame, (uint16_t)flen);
        LOG_I("Handshake request to host");
    }
}

/**
 * @brief  处理握手流程
 * @param  None
 * @retval None
 * @details  在等待握手状态下，周期性广播握手请求
 */
static void slave_process_handshake(void)
{
    uint32_t current_tick;
    uint32_t elapsed;

    /* 只在等待握手状态下广播 */
    if (g_slave_state != SLAVE_STATE_WAIT_HANDSHAKE) {
        return;
    }

    current_tick = HAL_GetTick();

    /* 处理时间戳回绕 */
    if (current_tick >= g_last_handshake_tick) {
        elapsed = current_tick - g_last_handshake_tick;
    } else {
        elapsed = (0xFFFFFFFFU - g_last_handshake_tick) + current_tick + 1U;
    }

    /* 每1秒广播一次 */
    if (elapsed >= HANDSHAKE_INTERVAL_MS) {
        slave_broadcast_handshake_request();
        g_last_handshake_tick = current_tick;
    }
}

/**
 * @brief  ERROR 状态下允许的命令：握手、只读查询、复位、故障查询
 * @param  cmd 命令码
 * @retval 1=允许，0=拒绝
 */
static uint8_t slave_cmd_allowed_in_error(uint8_t cmd)
{
    uint8_t allowed;

    switch (cmd) {
    case CMD_HAND_SHAKE:
    case CMD_GET_SOFTWARE_VERSION:
    case CMD_GET_HARDWARE_VERSION:
    case CMD_GET_SERIAL_NUMBER:
    case CMD_CTRL_SOFT_RESET:
    case CMD_GET_FAULT:
    case CMD_GET_SELF_CHECK_RESULT:
    case CMD_CTRL_LOW_POWER_MODE:
    case CMD_CTRL_IAP:
    case CMD_GET_IAP_RESULT:
    case SLAVE_CMD_GET_CATHETER_INFO:
    case SLAVE_CMD_GET_WORK_MODE:
    case SLAVE_CMD_GET_ELEC_BITMAP:
    case SLAVE_CMD_GET_LOOP_IMP_DATA:
    case SLAVE_CMD_GET_CONTACT_IMP_DATA:
    case SLAVE_CMD_GET_NEG_PAD_STATE:
    case SLAVE_CMD_GET_IMP_CAL_RESULT:
    case SLAVE_CMD_GET_IMP_CAL_STATUS:
        allowed = 1U;
        break;
    default:
        allowed = 0U;
        break;
    }

    return allowed;
}

/**
 * @brief  已握手后周期发送空载荷 0x10
 * @param  None
 * @retval None
 */
static void slave_process_heartbeat(void)
{
    uint32_t current_tick;
    uint32_t elapsed;

    if ((g_slave_state != SLAVE_STATE_ACTIVE) &&
        (g_slave_state != SLAVE_STATE_ERROR)) {
        return;
    }
    if (cmd_get_loop_imp_upload_enable() == 0U) {
        return;
    }

    current_tick = HAL_GetTick();

    if (current_tick >= g_last_heartbeat_tick) {
        elapsed = current_tick - g_last_heartbeat_tick;
    } else {
        elapsed = (0xFFFFFFFFU - g_last_heartbeat_tick) + current_tick + 1U;
    }

    if (elapsed >= HEARTBEAT_INTERVAL_MS) {
        (void)slave_send_upload_frame(CMD_HEARTBEAT, NULL, 0U);
        g_last_heartbeat_tick = current_tick;
    }
}

/**
 * @brief  命令处理服务的响应回调函数
 * @param  cmd 命令码
 * @param  result 命令处理结果
 * @retval None
 */
static void slave_cmd_response_callback(uint8_t cmd, const cmd_result_t *result)
{
    uint8_t frame[512U];
    int flen;

    if (result == NULL) {
        return;
    }

    /* 构建并发送应答帧，应答码在帧结构中，数据载荷直接使用result->resp_data */
    flen = slave_build_response_frame(frame, (uint16_t)sizeof(frame),
                                     cmd,
                                     result->ack_code,         /* 应答码 */
                                     result->resp_data,        /* 数据载荷 */
                                     result->resp_len);         /* 数据长度 */

    if ((flen > 0) && (port != NULL)) {
        (void)serial_write(port, frame, (uint16_t)flen);
        LOG_D("Send response for cmd=0x%02X, ack=0x%02X", cmd, result->ack_code);
    }
}

/**
 * @brief  获取从机当前状态
 * @param  None
 * @retval 当前从机状态
 */
slave_state_t slave_get_state(void)
{
    return g_slave_state;
}

/**
 * @brief  进入 ERROR 状态（WAIT_HANDSHAKE 时不切换，以免打断握手）
 * @param  None
 * @retval None
 */
void slave_enter_error_state(void)
{
    if (g_slave_state == SLAVE_STATE_WAIT_HANDSHAKE) {
        return;
    }
    if (g_slave_state != SLAVE_STATE_ERROR) {
        g_slave_state = SLAVE_STATE_ERROR;
        LOG_W("Slave enter ERROR");
    }
}

/**
 * @brief  通信丢失恢复后离开 ERROR
 * @param  None
 * @retval None
 * @note  仅从 ERROR 回到 ACTIVE。尚未与中控握手时保持等待握手。
 */
void slave_leave_error_state(void)
{
    if (g_slave_state == SLAVE_STATE_ERROR) {
        g_slave_state = SLAVE_STATE_ACTIVE;
        LOG_W("Slave leave ERROR");
    }
}

/**
 * @brief  发送主动上传帧（从机->上位机，无需应答）
 * @param  cmd 命令码
 * @param  data 数据载荷指针
 * @param  data_len 数据载荷长度
 * @retval 0 成功
 * @retval -1 失败
 */
int slave_send_upload_frame(uint8_t cmd, const uint8_t *data, uint16_t data_len)
{
    uint8_t frame[512U];
    int flen;

    if (port == NULL) {
        return -1;
    }

    /* ERROR 下禁止产品数据上传，心跳与故障上报除外 */
    if (g_slave_state == SLAVE_STATE_ERROR) {
        if ((cmd == SLAVE_CMD_UPLOAD_LOOP_IMP_DATA) ||
            (cmd == SLAVE_CMD_UPLOAD_CONTACT_IMP_DATA) ||
            (cmd == SLAVE_CMD_UPLOAD_NEG_PAD_STATE)) {
            return -1;
        }
    } 
    /* 构建主动上传帧（使用custom_build_frame，不需要应答码） */
    flen = custom_build_frame(frame, (uint16_t)sizeof(frame),
                             PRODUCT_ADDR,
                             cmd,
                             SELF_BOARD_ADDR,
                             data, data_len);
    
    if (flen > 0) {
        (void)serial_write(port, frame, (uint16_t)flen);
        LOG_D("Send upload frame: cmd=0x%02X, len=%d", cmd, (int)data_len);
        return 0;
    }
    
    return -1;
}
