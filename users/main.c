/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : main.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-12-16
 * @brief     : 回路阻抗采集板应用入口
 *                   1.初始化板级外设与业务模块
 *                   2.周期主动上传回路阻抗、贴靠阻抗与负极板贴靠
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.完成系统初始化与主循环调度
 *
 *******************************************************************************
 */
/*------------------------------ include --------------------------------------*/

#include "board.h"
#include "bsp_usart.h"
#include "sys_conf.h"
#include "major_logic.h"
#include "stimer.h"
#include "safety.h"
#include "custom_slave.h"
#include "custom_host.h"
#include "contact_imp.h"
#include "cmd_handler.h"
#include "neg_pad_state.h"
#include "fault.h"

/* 后续可能需要删除的头文件 */
#include "loop_imp.h"
#include "port_ctrl.h"
#include "ad5940.h"

#define  LOG_TAG             "main"
#define  LOG_LVL             4
#include "log.h"

/*------------------------------ Macro definition -----------------------------*/
#define LOOP_IMP_UPLOAD_PERIOD_MS     (200U)  /**< 回路阻抗主动上传周期 */
#define CONTACT_IMP_UPLOAD_PERIOD_MS  (200U)  /**< 贴靠阻抗主动上传周期 */
#define NEG_PAD_UPLOAD_PERIOD_MS      (300U)  /**< 负极板贴靠主动上传周期 */
#ifndef CONTACT_BOARD_STUB
#define CONTACT_BOARD_STUB            (0)     /**< 1=单板测试桩，不访问真实贴靠阻抗采集板 */
#endif

/*------------------------------ typedef definition ---------------------------*/

/*------------------------------ variables prototypes -------------------------*/

#if (CONTACT_BOARD_STUB == 0)
static host_handle_t g_host1 = NULL;  /**< 面向贴靠阻抗采集板的主机句柄 */
#endif
static host_handle_t g_host2 = NULL;  /**< 预留主机句柄 */
static stimer_t g_loop_imp_upload_timer;     /**< 回路阻抗上传定时器 */
static stimer_t g_contact_imp_upload_timer;  /**< 贴靠阻抗上传定时器 */
static stimer_t g_neg_pad_upload_timer;      /**< 负极板贴靠上传定时器 */
/* 已上报的杆对轮次，用于「每轮一帧」判新轮 */
static uint32_t g_loop_upload_round = 0U;

/*------------------------------ function prototypes --------------------------*/

#if (CONTACT_BOARD_STUB == 0)
/**
 * @brief  贴靠阻抗采集板主动上传回调
 * @param  cmd 上传命令码
 * @param  data 上传载荷
 * @param  len 载荷长度
 * @retval None
 */
static void upload_callback(uint8_t cmd, const uint8_t *data, uint16_t len)
{
    LOG_I("Upload: cmd=0x%02X, len=%d", cmd, len);
    if (cmd == HOST_CMD_UPLOAD_CONTACT_IMP_DATA) {
        contact_imp_store_upload_data(data, len);
    } else if (cmd == HOST_CMD_UPLOAD_CONTACT_IMP_CAL) {
        contact_imp_handle_cal_upload(data, len);
    }
}

/**
 * @brief  贴靠阻抗采集板异常复位回调（主机已清队列，即将重握手）
 * @param  board_addr 从机地址，本回调未使用
 * @retval None
 */
static void contact_board_reset_callback(uint8_t board_addr)
{
    (void)board_addr;
    contact_imp_on_board_reset();
}

/**
 * @brief  贴靠阻抗采集板通信丢失回调，锁存对应故障
 * @param  board_addr 从机地址，本回调未使用
 * @retval None
 */
static void contact_board_lost_callback(uint8_t board_addr)
{
    (void)board_addr;
    fault_set(FAULT_CODE_CONTACT_LOST);
}
/**
 * @brief  贴靠阻抗采集板主机观测进入就绪
 * @param  board_addr 从机地址，本回调未使用
 * @retval None
 */
static void contact_host_active_callback(uint8_t board_addr)
{
    (void)board_addr;
    contact_imp_on_host_active();
}
#endif

/**
 * @brief  判断当前是否允许产品主动上传
 * @param  None
 * @retval 1=允许，0=禁止（上传关闭、从机未就绪、故障或校准进行中）
 */
static uint8_t upload_allowed(void)
{
    uint8_t allowed = 0U;

    if ((cmd_get_loop_imp_upload_enable() != 0U) &&
        (slave_get_state() == SLAVE_STATE_ACTIVE) &&
        (fault_is_error() == 0U) &&
        (cmd_cal_is_busy() == 0U)) {
        allowed = 1U;
    }
    return allowed;
}

/**
 * @brief  回路阻抗上传定时回调
 * @param  arg 定时器参数，未使用
 * @retval None
 * @note  仅在回路测量且采样就绪时发送；杆对循环放电按轮次发六对值
 */
static void loop_imp_upload_timer_callback(void *arg)
{
    float loop_imp_pair[PORT_PAIR_COUNT];
    float loop_imp_data;
    uint32_t round_seq;
    uint8_t n;

    (void)arg;
    if (upload_allowed() == 0U) {
        return;
    }
    if (port_ctrl_is_imp_cal_session_active()) {
        return;
    }
    if (port_ctrl_get_mode() != PORT_MODE_LOOP_IMP) {
        return;
    }
    if (cmd_loop_sample_ready() == 0U) {
        return;
    }

    if (loop_imp_pair_cycle_is_active() != 0U) {
        /* 按对扫掠：一轮一帧，同一轮不重复发 */
        round_seq = loop_imp_round_seq();
        if (round_seq == g_loop_upload_round) {
            return;
        }
        g_loop_upload_round = round_seq;

        n = loop_imp_copy_pair_data(loop_imp_pair, (uint8_t)PORT_PAIR_COUNT);
        LOG_D("Upload loop imp pairs: %.2f %.2f %.2f %.2f %.2f %.2f Ohm",
              (double)loop_imp_pair[0], (double)loop_imp_pair[1],
              (double)loop_imp_pair[2], (double)loop_imp_pair[3],
              (double)loop_imp_pair[4], (double)loop_imp_pair[5]);
        (void)slave_send_upload_frame(SLAVE_CMD_UPLOAD_LOOP_IMP_DATA,
                                      (const uint8_t *)loop_imp_pair,
                                      (uint16_t)((uint32_t)n * sizeof(float)));
        return;
    }

    loop_imp_data = loop_imp_get_data();
    LOG_D("Upload loop imp: %.2f Ohm", (double)loop_imp_data);
    (void)slave_send_upload_frame(SLAVE_CMD_UPLOAD_LOOP_IMP_DATA,
                                 (const uint8_t *)&loop_imp_data,
                                 sizeof(float));
}

/**
 * @brief  贴靠阻抗上传定时回调
 * @param  arg 定时器参数，未使用
 * @retval None
 * @note  仅在贴靠测量且采样就绪时发送 24 字节载荷
 */
static void contact_imp_upload_timer_callback(void *arg)
{
    uint8_t contact_buf[24];

    (void)arg;
    if (upload_allowed() == 0U) {
        return;
    }
    if (port_ctrl_is_imp_cal_session_active()) {
        return;
    }
    if (port_ctrl_get_mode() != PORT_MODE_CONTACT_IMP) {
        return;
    }
    if (cmd_contact_sample_ready() == 0U) {
        return;
    }
    contact_imp_get_data_for_upload(contact_buf, 24U);
    (void)slave_send_upload_frame(SLAVE_CMD_UPLOAD_CONTACT_IMP_DATA,
                                 contact_buf,
                                 24U);
}

/**
 * @brief  负极板贴靠上传定时回调
 * @param  arg 定时器参数，未使用
 * @retval None
 */
static void neg_pad_upload_timer_callback(void *arg)
{
    uint8_t data[2];

    (void)arg;
    if (upload_allowed() == 0U) {
        return;
    }
    neg_pad_state_get_current(&data[0], &data[1]);
    (void)slave_send_upload_frame(SLAVE_CMD_UPLOAD_NEG_PAD_STATE, data, 2U);
}

/*------------------------------ application ----------------------------------*/

/**
 * @brief  应用入口：初始化各模块后进入主循环调度
 * @param  None
 * @retval 返回值
 */
int main(void)
{
    /* 底层驱动初始化 */
    board_init();
    
    /* 系统服务初始化 */
    stimer_init(HAL_GetTick);
   
    /* 协议应用层初始化 */
    fault_init();
    slave_proto_init();
    if (port_ctrl_init() != 0) {
        LOG_E("port_ctrl_init failed");
        fault_set(FAULT_CODE_TCA6424);
    }
    
#if (CONTACT_BOARD_STUB == 1)
    LOG_W("CONTACT_BOARD_STUB=1: contact board bypassed (board test only)");
    if (contact_imp_init(NULL) != 0) {
        LOG_E("Contact imp stub init failed");
        return -1;
    }
#else
    /* 初始化主机 */
    g_host1 = host_init("uart3", 0x06, upload_callback);
    if (g_host1 == NULL) {
        LOG_E("Host init failed");
        return -1;
    }
    host_set_slave_reset_callback(g_host1, contact_board_reset_callback);
    host_set_active_callback(g_host1, contact_host_active_callback);
    host_set_liveness_lost_callback(g_host1, contact_board_lost_callback);
    
    /* 初始化贴靠检测模块 */
    if (contact_imp_init(g_host1) != 0) {
        LOG_E("Contact imp app init failed");
        return -1;
    }
    /* 贴靠板尚未握手，先锁存通信丢失；握手成功后清除 */
    fault_set(FAULT_CODE_CONTACT_LOST);
#endif

    /* 初始化负极板贴靠状态检测模块 */
    neg_pad_state_init();
    
    /* 应用主逻辑协调器初始化 */
    major_logic_init();

    /* 初始化回路阻抗测量模块 */
    if (loop_imp_init() != 0) {
        LOG_E("loop_imp_init failed");
        fault_set(FAULT_CODE_AD5940);
    }
    
    (void)stimer_create(&g_loop_imp_upload_timer,
                        LOOP_IMP_UPLOAD_PERIOD_MS,
                        STIMER_AUTO_RELOAD,
                        loop_imp_upload_timer_callback,
                        NULL);
    (void)stimer_start(&g_loop_imp_upload_timer);

    (void)stimer_create(&g_contact_imp_upload_timer,
                        CONTACT_IMP_UPLOAD_PERIOD_MS,
                        STIMER_AUTO_RELOAD,
                        contact_imp_upload_timer_callback,
                        NULL);
    (void)stimer_start(&g_contact_imp_upload_timer);

    (void)stimer_create(&g_neg_pad_upload_timer,
                        NEG_PAD_UPLOAD_PERIOD_MS,
                        STIMER_AUTO_RELOAD,
                        neg_pad_upload_timer_callback,
                        NULL);
    (void)stimer_start(&g_neg_pad_upload_timer);
    
    /* 安全模块初始化 */
    (void)safety_init();
    LOG_I("System init success");
    
    while (1)
    {
        slave_proto_task();
        neg_pad_state_task();
#if (CONTACT_BOARD_STUB == 0)
        host_task(g_host1);
#endif
        major_logic_task();     /* 主逻辑协调任务 */
        loop_imp_task();
        loop_imp_calibration_task();
        neg_pad_calibration_task();
        cmd_handler_calibration_task();
        stimer_service();       /* 软件定时器服务 */
        safety_task();          /* 安全任务 */
        bsp_uart_poll();        /* 打印 UART 溢出等锁存错误 */
    }
}

/**
 * @brief  ADC 窗口看门狗越界回调，转交负极板贴靠检测
 * @param  hadc 触发回调的 ADC 句柄
 * @retval None
 */
void HAL_ADC_LevelOutOfWindowCallback(ADC_HandleTypeDef* hadc)
{
    neg_pad_state_handle_awd_callback(hadc);
}
/******************************* End Of File ************************************/
