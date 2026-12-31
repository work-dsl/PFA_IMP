/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : contact_imp.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2024-12-XX
 * @brief     : 贴靠检测模块实现
 * @attention : 使用前需要先调用 contact_imp_init() 进行初始化
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现贴靠检测板应用层功能 2.封装继电器控制、检测控制、数据获取功能
 *       V1.1 : 1.贴靠校准改为下发 0xA0，完成态由 0xA1 主动上传
 *       V1.2 : 1.CONTACT_BOARD_STUB 单板测试桩，不访问真实贴靠板
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "contact_imp.h"
#include "sys_conf.h"
#include "custom_host.h"
#include "custom_slave.h"
#include "cmd_handler.h"
#include "port_ctrl.h"
#include "proto_custom.h"
#include "fault.h"
#include <string.h>

#define  LOG_TAG             "contact_imp"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
#define CONTACT_IMP_DATA_BYTES              (24U)   /**< 6×float 贴靠阻抗数据字节数 */
#ifndef CONTACT_BOARD_STUB
#define CONTACT_BOARD_STUB                  (0)     /**< 1=单板测试桩，不访问真实贴靠阻抗采集板 */
#endif
#if (CONTACT_BOARD_STUB == 1)
#define CONTACT_IMP_STUB_OHM                (100.0f) /**< 单板测试桩固定阻抗，Ω */
#endif

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

#if (CONTACT_BOARD_STUB == 0)
/**
 * @brief 主机实例句柄（与贴靠检测板通信的通道）
 */
static host_handle_t g_contact_imp_host = NULL;
#endif

/**
 * @brief 数据回调函数指针
 */
static contact_imp_data_callback_t g_data_callback = NULL;

/**
 * @brief 6 路贴靠阻抗数据
 */
static float imp_data[6] = {0};
static float imp_data_temp[6] = {0};

/**
 * @brief 贴靠校准完成状态（0xFF=未完成，0x00=成功，其余为失败）
 * @note 由贴靠板主动上传 0xA1 置位；0xA0 同步 ACK 仅表示已接受
 */
static volatile uint8_t g_contact_cal_ack = 0xFFU;

#if (CONTACT_BOARD_STUB == 0)
/**
 * @brief 贴靠板复位后需恢复继电器/检测的挂起标志（1=挂起）
 */
static uint8_t g_restore_pending = 0U;
#endif

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/
#if (CONTACT_BOARD_STUB == 1)
static void contact_imp_load_stub_data(void);
#else
static void contact_imp_cmd_callback(uint8_t cmd, uint8_t ack,
                                     const uint8_t *data, uint16_t len);
#endif

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化贴靠检测板应用层
 * @param  host 主机实例句柄（与贴靠检测板通信的通道）
 * @retval 0 成功
 * @retval -1 失败
 */
int contact_imp_init(host_handle_t host)
{
#if (CONTACT_BOARD_STUB == 1)
    (void)host;
    g_data_callback = NULL;
    contact_imp_load_stub_data();
    LOG_W("Contact board STUB enabled: commands bypassed");
    return 0;
#else
    if (host == NULL) {
        LOG_E("Invalid host handle");
        return -1;
    }

    g_contact_imp_host = host;
    g_data_callback = NULL;

    LOG_I("Contact impedance app initialized");
    return 0;
#endif
}

/**
 * @brief  控制贴靠阻抗继电器
 * @param  state 继电器状态（0=关闭，1=打开）
 * @retval 0 成功（命令已加入队列）
 * @retval -1 失败
 */
int contact_imp_ctrl_relay(uint8_t state)
{
#if (CONTACT_BOARD_STUB == 1)
    LOG_D("STUB contact imp relay=%u", (unsigned)state);
    return 0;
#else
    /* 使用静态变量保存数据，确保在异步发送时数据有效 */
    static uint8_t data[1];

    if (g_contact_imp_host == NULL) {
        LOG_E("Contact imp app not initialized");
        return -1;
    }

    data[0] = state;

    LOG_D("contact imp ctrl = %d", state);

    return host_send_cmd(g_contact_imp_host,
                        HOST_CMD_CTRL_CONTACT_IMP_RELAY,
                        data, 1U,
                        contact_imp_cmd_callback);
#endif
}

/**
 * @brief  控制贴靠阻抗检测启动/停止
 * @param  state 检测状态（0=停止，1=启动）
 * @retval 0 成功（命令已加入队列）
 * @retval -1 失败
 */
int contact_imp_ctrl_detect(uint8_t state)
{
#if (CONTACT_BOARD_STUB == 1)
    LOG_D("STUB contact imp detect=%u", (unsigned)state);
    return 0;
#else
    /* 使用静态变量保存数据，确保在异步发送时数据有效 */
    static uint8_t data[1];

    if (g_contact_imp_host == NULL) {
        LOG_E("Contact imp app not initialized");
        return -1;
    }

    data[0] = state;

    return host_send_cmd(g_contact_imp_host,
                        HOST_CMD_CTRL_CONTACT_IMP_DETECT,
                        data, 1U,
                        contact_imp_cmd_callback);
#endif
}

/**
 * @brief  获取贴靠阻抗数据（异步）
 * @param  callback 数据回调函数（可为NULL）
 * @retval 0 成功（命令已加入队列）
 * @retval -1 失败
 */
int contact_imp_get_data(contact_imp_data_callback_t callback)
{
#if (CONTACT_BOARD_STUB == 1)
    g_data_callback = callback;
    contact_imp_load_stub_data();
    if (g_data_callback != NULL) {
        g_data_callback((const uint8_t *)imp_data, CONTACT_IMP_DATA_BYTES);
    }
    LOG_D("STUB contact imp data ready");
    return 0;
#else
    if (g_contact_imp_host == NULL) {
        LOG_E("Contact imp app not initialized");
        return -1;
    }

    /* 保存回调函数 */
    g_data_callback = callback;

    return host_send_cmd(g_contact_imp_host,
                        HOST_CMD_REQ_CONTACT_IMP_DATA,
                        NULL, 0U,
                        contact_imp_cmd_callback);
#endif
}

/**
 * @brief  设置数据回调函数
 * @param  callback 回调函数指针
 * @retval None
 */
void contact_imp_set_data_callback(contact_imp_data_callback_t callback)
{
    g_data_callback = callback;
}

/**
 * @brief  存储贴靠检测板主动上传的贴靠阻抗数据（0x34）到内部 imp_data
 * @param  data
 * @param  len
 * @retval None
 */
void contact_imp_store_upload_data(const uint8_t *data, uint16_t len)
{
    if ((data != NULL) && (len >= CONTACT_IMP_DATA_BYTES)) {
        (void)memcpy(imp_data_temp, data, CONTACT_IMP_DATA_BYTES);
        imp_data[0] = imp_data_temp[0];
        imp_data[1] = imp_data_temp[3];
        imp_data[2] = imp_data_temp[1];
        imp_data[3] = imp_data_temp[4];
        imp_data[4] = imp_data_temp[2];
        imp_data[5] = imp_data_temp[5];
        LOG_D("contact_imp_data:[0] = %f,[1] = %f,[2] = %f,[3] = %f,[4] = %f,[5] = %f",
                imp_data[0],imp_data[1],imp_data[2],imp_data[3],imp_data[4],imp_data[5]);
    }
}

/**
 * @brief  获取当前贴靠阻抗数据用于向上位机上传（0x51）
 * @param  buf
 * @param  buf_size
 * @retval None
 */
void contact_imp_get_data_for_upload(uint8_t *buf, uint16_t buf_size)
{
    if ((buf != NULL) && (buf_size >= CONTACT_IMP_DATA_BYTES)) {
        (void)memcpy(buf, (const void *)imp_data, CONTACT_IMP_DATA_BYTES);
    }
}

/**
 * @brief  向贴靠检测板发送阻抗校准命令（0xA0，仅阻值 2 字节）
 * @param  cal_value
 * @retval 返回值
 */
int contact_imp_send_calibration(uint16_t cal_value)
{
#if (CONTACT_BOARD_STUB == 1)
    g_contact_cal_ack = (uint8_t)ACK_OK;
    LOG_I("STUB contact calibration done: cal_value=0x%04X", (unsigned)cal_value);
    return 0;
#else
    /* 使用静态变量保存数据，确保在异步发送时数据有效 */
    static uint8_t data[2];

    if (g_contact_imp_host == NULL) {
        LOG_E("Contact imp app not initialized");
        return -1;
    }

    data[0] = (uint8_t)(cal_value & 0xFFU);
    data[1] = (uint8_t)((cal_value >> 8U) & 0xFFU);

    g_contact_cal_ack = 0xFFU;

    return host_send_cmd(g_contact_imp_host,
                        HOST_CMD_CONTACT_IMP_CAL,
                        data, 2U,
                        contact_imp_cmd_callback);
#endif
}

/**
 * @brief  处理贴靠板主动上传的校准完成帧（0xA1）
 * @param  data
 * @param  len
 * @retval None
 * @note  板卡地址已在帧头，载荷仅含执行结果：data[0]=结果（0x00=成功，其它=失败）；
 * 无载荷视为协议异常，按失败处理
 */
void contact_imp_handle_cal_upload(const uint8_t *data, uint16_t len)
{
    if ((data != NULL) && (len >= 1U)) {
        g_contact_cal_ack = data[0];
    } else {
        /* 无载荷：协议异常，视为校准失败 */
        g_contact_cal_ack = (uint8_t)ACK_ERR_UNKNOWN;
    }
    LOG_I("Contact calibration done via 0xA1: status=0x%02X", g_contact_cal_ack);
}

/**
 * @brief  获取贴靠校准完成状态
 * @param  None
 * @retval 返回值
 */
uint8_t contact_imp_get_cal_ack(void)
{
    return g_contact_cal_ack;
}

/**
 * @brief  清除贴靠校准应答状态
 * @param  None
 * @retval None
 */
void contact_imp_clear_cal_ack(void)
{
    g_contact_cal_ack = 0xFFU;
}

/**
 * @brief  清空本地贴靠阻抗缓存数据
 * @param  None
 * @retval None
 */
void contact_imp_clear_data(void)
{
    (void)memset(imp_data, 0, sizeof(imp_data));
    (void)memset(imp_data_temp, 0, sizeof(imp_data_temp));
    g_contact_cal_ack = 0xFFU;
#if (CONTACT_BOARD_STUB == 1)
    contact_imp_load_stub_data();
#endif
}

/**
 * @brief  贴靠板异常复位时的业务处理
 * @param  None
 * @retval None
 */
void contact_imp_on_board_reset(void)
{
#if (CONTACT_BOARD_STUB == 1)
    contact_imp_clear_data();
    LOG_W("STUB: ignore contact board reset");
#else
    contact_imp_clear_data();
    g_restore_pending = 0U;

    /* 异常复位一律锁存为设备级故障；ERROR 期间不恢复 0x31/0x32 */
    fault_set(FAULT_CODE_CONTACT_RESET);
    LOG_W("Contact board abnormal reset");
#endif
}

/**
 * @brief  主机进入 ACTIVE 后恢复贴靠检测
 * @param  None
 * @retval None
 */
void contact_imp_on_host_active(void)
{
#if (CONTACT_BOARD_STUB == 1)
    LOG_D("STUB: skip host active restore");
#else
    if (g_restore_pending == 0U) {
        return;
    }

    g_restore_pending = 0U;

    if (fault_is_error() != 0U) {
        LOG_I("Skip contact restore: board in ERROR");
        return;
    }
    if (port_ctrl_get_mode() != PORT_MODE_CONTACT_IMP) {
        LOG_I("Skip contact restore: mode changed");
        return;
    }

    /* 重发继电器与检测启动，恢复贴靠板主动上传 0x34 */
    if (contact_imp_ctrl_relay(1U) != 0) {
        LOG_E("Restore contact relay(0x31) failed");
    }
    if (contact_imp_ctrl_detect(1U) != 0) {
        LOG_E("Restore contact detect(0x32) failed");
    } else {
        LOG_I("Contact detect restored after board reset (0x31/0x32)");
    }
#endif
}

/* Private functions ---------------------------------------------------------*/

#if (CONTACT_BOARD_STUB == 1)
/**
 * @brief  填充单板测试用贴靠阻抗桩数据
 * @param  None
 * @retval None
 */
static void contact_imp_load_stub_data(void)
{
    imp_data[0] = CONTACT_IMP_STUB_OHM;
    imp_data[1] = CONTACT_IMP_STUB_OHM;
    imp_data[2] = CONTACT_IMP_STUB_OHM;
    imp_data[3] = CONTACT_IMP_STUB_OHM;
    imp_data[4] = CONTACT_IMP_STUB_OHM;
    imp_data[5] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[0] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[1] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[2] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[3] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[4] = CONTACT_IMP_STUB_OHM;
    imp_data_temp[5] = CONTACT_IMP_STUB_OHM;
}
#endif

/**
 * @brief 命令应答回调函数
 * @param cmd 命令码
 * @param ack 应答码
 * @param data 应答数据指针
 * @param len 应答数据长度
 * @note 0xA0 的同步 ACK 仅表示已接受，完成态由 0xA1 置位；错误或超时则立即记失败。
 *       若 0xA1 已先到达，后续错误回调忽略。数据请求成功时更新本地缓存并调用数据回调。
 */
#if (CONTACT_BOARD_STUB == 0)
static void contact_imp_cmd_callback(uint8_t cmd, uint8_t ack,
                                     const uint8_t *data, uint16_t len)
{
    /* 0xA0：同步 ACK 仅表示已接受，完成态由 0xA1 置位；错误/超时则立即失败 */
    if (cmd == HOST_CMD_CONTACT_IMP_CAL) {
        if ((ack == (uint8_t)ACK_OK) || (ack == CONTACT_ACK_IN_PROGRESS)) {
            LOG_D("Contact calibration accepted: ack=0x%02X", ack);
        } else if (g_contact_cal_ack == 0xFFU) {
            g_contact_cal_ack = ack;
            LOG_E("Contact calibration cmd failed: ack=0x%02X", ack);
        } else {
            /* 0xA1 已先于超时到达，忽略后续错误回调 */
            LOG_D("Contact calibration ack ignored (already done): ack=0x%02X", ack);
        }
        return;
    }

    if (ack == ACK_OK) {
        switch (cmd) {
        case HOST_CMD_CTRL_CONTACT_IMP_RELAY:
            LOG_I("Relay control OK");
            break;
            
        case HOST_CMD_CTRL_CONTACT_IMP_DETECT:
            LOG_I("Detect control OK");
            break;
                
        case HOST_CMD_REQ_CONTACT_IMP_DATA:
            /* 调用数据回调函数 */
            if (g_data_callback != NULL) {
                g_data_callback(data, len);
            }
            LOG_D("Contact impedance data received, len=%d", (int)len);
            if ((data != NULL) && (len >= CONTACT_IMP_DATA_BYTES)) {
                (void)memcpy(imp_data, data, CONTACT_IMP_DATA_BYTES);
            }
            LOG_D("contact_imp_data:[0] = %f,[1] = %f,[0] = %f,[2] = %f,[3] = %f,[4] = %f,[5] = %f",
                  imp_data[0],imp_data[1],imp_data[2],imp_data[3],imp_data[4],imp_data[5]);
            break;
            
        default:
            break;
        }
    } else {
        LOG_E("Command 0x%02X failed, ack=0x%02X", cmd, ack);
    }
}
#endif
