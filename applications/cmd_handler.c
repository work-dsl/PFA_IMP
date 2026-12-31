/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : cmd_handler.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 命令处理服务实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "cmd_handler.h"
#include "proto_custom.h"
#include "data_mgmt.h"
#include "port_ctrl.h"
#include "major_logic.h"
#include "errno-base.h"
#include "custom_host.h"
#include "contact_imp.h"
#include "loop_imp.h"
#include "neg_pad_state.h"
#include "fault.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define  LOG_TAG             "cmd_handler"
#define  LOG_LVL             3
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
#define IMP_CAL_CTRL_EXIT           (0x00U)  /**< 退出校准会话 */
#define IMP_CAL_CTRL_ENTER          (0x01U)  /**< 进入校准会话 */
#define IMP_CAL_ACT_START           (0x00U)  /**< 启动校准或自检 */
#define IMP_CAL_ACT_STOP            (0x01U)  /**< 停止校准或自检 */
#define IMP_CAL_RESULT_OK           (0x00U)  /**< 校准/自检成功 */
#define IMP_CAL_RESULT_BUSY         (0x11U)  /**< 校准/自检进行中 */
#define IMP_CAL_RESULT_FAIL         (0x20U)  /**< 校准/自检失败 */
#define IMP_CAL_RESULT_ABORT        (0x21U)  /**< 校准/自检被中止 */
#define CMD_CAL_LOOP_TIMEOUT_MS     (20000U) /**< 回路阻抗采集校准超时 */
#define CMD_CAL_CONTACT_TIMEOUT_MS  (30000U) /**< 贴靠阻抗采集校准超时 */
#define CMD_CAL_NEGPAD_TIMEOUT_MS   (1000U)  /**< 中性电极检测校准超时 */
#define CONTACT_CAL_OHM_MIN         (1U)     /**< 贴靠校准阻抗下限，单位欧姆 */
#define CONTACT_CAL_OHM_MAX         (800U)   /**< 贴靠校准阻抗上限，单位欧姆 */
#define TXN_SLOT_RESET              (0U)     /**< 复位命令事务槽 */
#define TXN_SLOT_SELF               (1U)     /**< 自检命令事务槽 */
#define TXN_SLOT_CAL                (2U)     /**< 校准控制命令事务槽 */
#define TXN_SLOT_COUNT              (3U)     /**< 事务槽数量 */
#define CMD_VERSION_LEN             (7U)     /**< 版本字符串长度，形如 X.Y.Z */
#define CMD_SN_LEN                  (12U)    /**< 序列号长度 */
#define CMD_SELF_TEXEC_MS           (2000U)  /**< 自检应答中的预计耗时 */
#define CMD_LOOP_WINDOW_MS          (500U)   /**< 进入回路测量后的采样就绪窗口 */
#define CMD_CONTACT_WINDOW_MS       (200U)   /**< 进入贴靠测量后的采样就绪窗口 */
#define CMD_RESULT_FAIL             (0x20U)  /**< 自检失败结果码 */

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/**
 * @brief 响应回调函数指针
 */
static cmd_response_cb_t g_response_callback = NULL;

/**
 * @brief 回路阻抗数据主动上传使能标志
 */
static uint8_t g_loop_imp_upload_enable = 1U;

/**
 * @brief 校准命令异步处理子状态
 */
typedef enum {
    CMD_CAL_IDLE = 0,       /**< 无在途校准 */
    CMD_CAL_WAIT_LOOP,      /**< 等待回路阻抗采集校准完成 */
    CMD_CAL_WAIT_CONTACT,   /**< 等待贴靠阻抗采集校准完成 */
    CMD_CAL_WAIT_NEGPAD     /**< 等待中性电极检测校准完成 */
} cmd_cal_sub_t;

static cmd_cal_sub_t g_cal_sub = CMD_CAL_IDLE;           /**< 当前校准异步子状态 */
static uint32_t g_cal_wait_tick = 0U;                    /**< 本次校准启动时刻 */
static uint8_t  g_snap_measuring = 0U;                   /**< 进入校准会话前回路是否在测 */
static uint8_t  g_fixture_valid = 0U;                    /**< 校准阻抗是否已写入 */
static uint16_t g_fixture_value = 0U;                    /**< 本次校准阻抗夹具值 */
static uint8_t  g_cal_ever_started = 0U;                 /**< 是否曾启动过校准 */
static uint8_t  g_cal_last_result = IMP_CAL_RESULT_FAIL; /**< 最近一次校准结果 */
static uint8_t  g_sc_phase = 0U;                         /**< 自检进行中标志 */
static uint8_t  g_sc_report = 0U;                        /**< 自检结果待主动上传 */
static uint8_t  g_sc_ever = 0U;                          /**< 是否曾完成过自检 */
static uint8_t  g_sc_result = 0U;                        /**< 最近一次自检结果 */
static uint32_t g_loop_enter_tick = 0U;                  /**< 进入回路测量的时刻 */
static uint8_t  g_loop_ready = 0U;                       /**< 回路测量采样已就绪 */
static uint32_t g_contact_enter_tick = 0U;               /**< 进入贴靠测量的时刻 */
static uint8_t  g_contact_ready = 0U;                    /**< 贴靠测量采样已就绪 */

/**
 * @brief 可重放事务槽，用于同一同步字节的重复命令回放上次应答
 */
typedef struct {
    uint8_t valid;    /**< 槽内是否有有效记录 */
    uint8_t sync;     /**< 命令同步字节 */
    uint8_t ack;      /**< 上次应答码 */
    uint8_t len;      /**< 上次响应长度，最多 2 字节 */
    uint8_t data[2];  /**< 上次响应载荷 */
} cmd_txn_slot_t;

static cmd_txn_slot_t g_txn[TXN_SLOT_COUNT];  /**< 复位/自检/校准事务槽 */

/* Private function prototypes -----------------------------------------------*/
static void cmd_upload_imp_cal_status(uint8_t status);
static uint32_t cmd_cal_get_tick(void);
static uint32_t cmd_cal_elapsed_ms(uint32_t start_tick);
static void cmd_cal_reject_if_session(cmd_result_t *result);
static void cmd_cal_fill_texec(cmd_result_t *result, uint16_t t_ms);
static uint16_t cmd_cal_texec_ms(void);
static void cmd_cal_store_txn(uint8_t sync, const cmd_result_t *result);
static uint8_t cmd_cal_replay_txn(uint8_t sync, cmd_result_t *result);
static void cmd_txn_store(uint8_t slot, uint8_t sync, const cmd_result_t *result);
static uint8_t cmd_txn_replay(uint8_t slot, uint8_t sync, cmd_result_t *result);
static uint8_t cmd_version_ok(const uint8_t *text);
static uint8_t cmd_sn_ok(const uint8_t *text);
static void cmd_copy_version7(uint8_t *dst, const char *src);
static void cmd_on_meas_mode(uint8_t mode);
static uint8_t cmd_mode_matches_cal(uint8_t kind, uint8_t mode);
static void cmd_self_check_finish(uint8_t result_code);
static void cmd_self_check_execute(void);
static void cmd_cal_restore_measuring(void);

/* Exported variables  -------------------------------------------------------*/

/* Private functions ---------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  设置响应回调函数
 * @param  cb 回调函数指针
 * @retval None
 */
void cmd_handler_set_response_callback(cmd_response_cb_t cb)
{
    g_response_callback = cb;
}

/**
 * @brief  处理获取软件版本命令
 * @param  payload
 * @param  len
 * @param  result
 * @retval None
 */
void cmd_handle_get_software_version(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        LOG_W("Get SW version rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    cmd_copy_version7(result->resp_data, data_mgmt_get_sw_version());
    result->resp_len = CMD_VERSION_LEN;
    result->ack_code = ACK_OK;
    LOG_I("Get SW version: %s", data_mgmt_get_sw_version());
}

/**
 * @brief  处理设置硬件版本命令
 * @param  payload
 * @param  len
 * @param  result
 * @retval None
 */
void cmd_handle_set_hardware_version(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret;

    result->resp_len = 0U;
    if ((payload == NULL) || (len != CMD_VERSION_LEN)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }
    if (cmd_version_ok(payload) == 0U) {
        LOG_W("HW version rejected");
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }
    ret = data_mgmt_set_hw_version((const char *)payload, len);
    if (ret == 0) {
        LOG_I("HW version set: %s", data_mgmt_get_hw_version());
        result->ack_code = ACK_OK;
    } else {
        LOG_E("HW version save failed");
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
    }
}

/**
 * @brief  处理获取硬件版本命令
 * @param  payload
 * @param  len
 * @param  result
 * @retval None
 */
void cmd_handle_get_hardware_version(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        LOG_W("Get HW version rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    cmd_copy_version7(result->resp_data, data_mgmt_get_hw_version());
    result->resp_len = CMD_VERSION_LEN;
    result->ack_code = ACK_OK;
    LOG_I("Get HW version: %s", data_mgmt_get_hw_version());
}

/**
 * @brief  处理设置序列号命令
 * @param  payload
 * @param  len
 * @param  result
 * @retval None
 */
void cmd_handle_set_serial_number(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret;

    result->resp_len = 0U;
    if ((payload == NULL) || (len != CMD_SN_LEN)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }
    if (cmd_sn_ok(payload) == 0U) {
        LOG_W("SN rejected");
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }
    ret = data_mgmt_set_sn_number((const char *)payload, len);
    if (ret == 0) {
        LOG_I("SN set: %s", data_mgmt_get_sn_number());
        result->ack_code = ACK_OK;
    } else {
        LOG_E("SN save failed");
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
    }
}

/**
 * @brief  处理获取序列号命令
 * @param  payload
 * @param  len
 * @param  result
 * @retval None
 */
void cmd_handle_get_serial_number(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    const char *sn_number;
    uint8_t i;

    (void)payload;

    if (len != 0U) {
        LOG_W("Get SN rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    sn_number = data_mgmt_get_sn_number();
    for (i = 0U; i < CMD_SN_LEN; i++) {
        result->resp_data[i] = (uint8_t)sn_number[i];
    }
    result->resp_len = CMD_SN_LEN;
    result->ack_code = ACK_OK;
    LOG_I("Get SN: %s", sn_number);
}

/**
 * @brief  处理系统复位命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_soft_reset(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    result->resp_len = 0U;
    if ((payload == NULL) || (len != 1U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }
    if (cmd_txn_replay(TXN_SLOT_RESET, payload[0], result) != 0U) {
        return;
    }
    if ((g_sc_phase != 0U) || (g_cal_sub != CMD_CAL_IDLE)) {
        result->ack_code = ACK_ERR_BUSY;
        cmd_txn_store(TXN_SLOT_RESET, payload[0], result);
        return;
    }
    result->ack_code = ACK_OK;
    cmd_txn_store(TXN_SLOT_RESET, payload[0], result);
    major_logic_request_reset();
    LOG_I("System reset requested");
}

/**
 * @brief  处理系统自检命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_self_check(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint8_t sync;
    uint8_t act;

    result->resp_len = 0U;
    if ((payload == NULL) || (len != 2U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }
    sync = payload[0];
    act = payload[1];
    if (cmd_txn_replay(TXN_SLOT_SELF, sync, result) != 0U) {
        return;
    }
    if (act == IMP_CAL_ACT_STOP) {
        if (g_sc_phase == 0U) {
            result->ack_code = ACK_ERR_OPERATE_INVALID;
        } else {
            g_sc_phase = 0U;
            cmd_cal_fill_texec(result, CMD_SELF_TEXEC_MS);
            cmd_self_check_finish(IMP_CAL_RESULT_ABORT);
        }
        cmd_txn_store(TXN_SLOT_SELF, sync, result);
        return;
    }
    if (act != IMP_CAL_ACT_START) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }
    if ((g_sc_phase != 0U) || (g_cal_sub != CMD_CAL_IDLE)) {
        result->ack_code = ACK_ERR_BUSY;
        cmd_txn_store(TXN_SLOT_SELF, sync, result);
        return;
    }
    g_sc_phase = 1U;
    LOG_I("Self check start");
    cmd_cal_fill_texec(result, CMD_SELF_TEXEC_MS);
    cmd_txn_store(TXN_SLOT_SELF, sync, result);
}

/**
 * @brief  处理查询自检结果命令
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，须为 0
 * @param  result 命令处理结果；进行中返回 0x11，否则返回最近一次结果
 * @retval None
 */
void cmd_handle_get_self_check_result(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        LOG_W("Get self check rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    if (g_sc_ever == 0U) {
        LOG_W("Get self check rejected: never started");
        result->ack_code = ACK_ERR_OPERATE_INVALID;
        result->resp_len = 0U;
        return;
    }
    result->ack_code = ACK_OK;
    if (g_sc_phase != 0U) {
        result->resp_data[0] = IMP_CAL_RESULT_BUSY;
    } else {
        result->resp_data[0] = g_sc_result;
    }
    result->resp_len = 1U;
    LOG_I("Get self check: 0x%02X", (unsigned)result->resp_data[0]);
}

/**
 * @brief  处理低功耗模式命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_low_power_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;
    (void)len;

    LOG_W("Low power mode unsupported");
    result->ack_code = ACK_ERR_UNSUP_CMD;
    result->resp_len = 0U;
}

/**
 * @brief  处理在线升级命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_iap(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;
    (void)len;

    LOG_W("IAP unsupported");
    result->ack_code = ACK_ERR_UNSUP_CMD;
    result->resp_len = 0U;
}

/**
 * @brief  处理查询在线升级结果命令，当前不支持
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，未使用
 * @param  result 命令处理结果，应答为不支持
 * @retval None
 */
void cmd_handle_get_iap_result(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;
    (void)len;

    LOG_W("IAP result unsupported");
    result->ack_code = ACK_ERR_UNSUP_CMD;
    result->resp_len = 0U;
}

/**
 * @brief  处理上传模式命令
 * @param  payload 数据载荷（1字节：1=开启周期主动上传，0=关闭，仅保留查询）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_upload_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    /* 参数检查：需要1字节 */
    if ((payload == NULL) || (len != 1U)) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    if (payload[0] == 1U) {
        g_loop_imp_upload_enable = 1U;
    } else if (payload[0] == 0U) {
        g_loop_imp_upload_enable = 0U;
    } else {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        result->resp_len = 0U;
        return;
    }

    LOG_I("Upload enable=%u", (unsigned)payload[0]);
    result->ack_code = ACK_OK;
    result->resp_len = 0;
}

/**
 * @brief  处理查询故障状态（0x12）
 * @param  payload 数据载荷（无）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_get_fault(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        LOG_W("Get fault rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    result->ack_code = ACK_OK;
    result->resp_data[0] = (uint8_t)fault_get();
    result->resp_len = 1U;
    LOG_I("Get fault: 0x%02X", (unsigned)result->resp_data[0]);
}

/**
 * @brief  获取回路阻抗数据主动上传使能状态
 * @param  None
 * @retval 1=使能，0=禁用
 */
uint8_t cmd_get_loop_imp_upload_enable(void)
{
    return g_loop_imp_upload_enable;
}

/**
 * @brief  查询是否有在途校准
 * @param  None
 * @retval 1=校准进行中，0=空闲
 */
uint8_t cmd_cal_is_busy(void)
{
    uint8_t busy = 0U;

    if (g_cal_sub != CMD_CAL_IDLE) {
        busy = 1U;
    }
    return busy;
}

/**
 * @brief  查询回路测量采样是否已就绪
 * @param  None
 * @retval 1=可读取或上传，0=尚未就绪
 * @note  杆对循环放电以完整轮次为门槛；否则进入回路测量后等待固定时间窗
 */
uint8_t cmd_loop_sample_ready(void)
{
    /* 按对扫掠：以「完成一个完整轮次」为就绪门槛，不用固定时间窗 */
    if (loop_imp_pair_cycle_is_active() != 0U) {
        return loop_imp_round_ready();
    }

    if ((g_loop_ready == 0U) &&
        (cmd_cal_elapsed_ms(g_loop_enter_tick) >= CMD_LOOP_WINDOW_MS)) {
        g_loop_ready = 1U;
    }
    return g_loop_ready;
}

/**
 * @brief  查询贴靠测量采样是否已就绪
 * @param  None
 * @retval 1=可读取或上传，0=尚未就绪
 */
uint8_t cmd_contact_sample_ready(void)
{
    if ((g_contact_ready == 0U) &&
        (cmd_cal_elapsed_ms(g_contact_enter_tick) >= CMD_CONTACT_WINDOW_MS)) {
        g_contact_ready = 1U;
    }
    return g_contact_ready;
}

/**
 * @brief  上位机重新握手时中止在途校准与自检，并停止回路测量
 * @param  None
 * @retval None
 */
void cmd_handler_on_host_reshake(void)
{
    if (g_cal_sub == CMD_CAL_WAIT_LOOP) {
        loop_imp_abort_calibration();
    } else if (g_cal_sub == CMD_CAL_WAIT_CONTACT) {
        contact_imp_clear_cal_ack();
    } else if (g_cal_sub == CMD_CAL_WAIT_NEGPAD) {
        neg_pad_abort_calibration();
    } else {
        /* 无在途校准 */
    }
    g_cal_sub = CMD_CAL_IDLE;
    g_sc_phase = 0U;
    (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
}

/**
 * @brief  设置阻抗数据主动上传使能
 * @param  enable 1=使能，0=禁用
 * @retval None
 */
void cmd_set_loop_imp_upload_enable(uint8_t enable)
{
    g_loop_imp_upload_enable = (enable != 0U) ? 1U : 0U;
}

/**
 * @brief  处理状态上传命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_status_upload(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;
    (void)len;

    /* 状态上传是非应答型命令，不需要回复 */
    result->ack_code = ACK_OK;
    result->resp_len = 0;

    LOG_D("Status upload received (no ACK required)");
}

/**
 * @brief  处理选择导管命令
 * @param  payload 数据载荷（2字节）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_select_catheter(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret = 0;
    port_cath_t catheter;

    if (port_ctrl_is_imp_cal_session_active()) {
        cmd_cal_reject_if_session(result);
        return;
    }
    if ((payload == NULL) || (len != 2U)) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    /* 杆对循环放电使能且正在按对采集：换导管会打断当前轮的位图，拒绝 */
    if ((port_ctrl_pair_cycle_is_enabled() != 0U) &&
        (port_ctrl_get_mode() == PORT_MODE_LOOP_IMP)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        result->resp_len = 0U;
        LOG_W("Select catheter rejected: pair cycle running");
        return;
    }
    
    /* 解析导管类型和规格 */
    catheter.type = (cath_type_t)payload[0];
    catheter.polarity = (cath_pol_t)payload[1];
    
    /* 调用端口控制模块选择导管 */
    ret = port_ctrl_select_catheter(catheter);
    if (ret == 0) {
        result->ack_code = ACK_OK;
        result->resp_len = 0;
        LOG_I("Catheter selected: type=%d, spec=%d", catheter.type, catheter.polarity);
    } else if (ret == -EINVAL) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        result->resp_len = 0;
        LOG_W("Invalid parameter");
    }
}

/**
 * @brief  处理获取导管信息命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_get_catheter_info(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    const port_cath_t *catheter = NULL;

    (void)payload;
    if (len != 0U) {
        LOG_W("Get catheter rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    catheter = port_ctrl_get_catheter();
    if (catheter == NULL) {
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
        result->resp_len = 0;
        LOG_E("Failed to get catheter info");
        return;
    }
    
    /* 返回当前导管信息（2字节：type + spec） */
    result->resp_data[0] = (uint8_t)catheter->type;
    result->resp_data[1] = (uint8_t)catheter->polarity;
    result->resp_len = 2U;
    result->ack_code = ACK_OK;
    LOG_I("Get catheter: type=%d, spec=%d", catheter->type, catheter->polarity);
}

/**
 * @brief  处理设置工作模式命令
 * @param  payload 数据载荷（1字节：工作模式）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_set_work_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret = 0;
    port_mode_t mode;

    if ((payload == NULL) || (len != 1U)) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    if (g_cal_sub != CMD_CAL_IDLE) {
        LOG_W("Reject work mode: calibration busy");
        result->ack_code = ACK_ERR_BUSY;
        result->resp_len = 0U;
        return;
    }
    if (port_ctrl_is_imp_cal_session_active() &&
        (cmd_mode_matches_cal(port_ctrl_get_imp_cal_kind(), payload[0]) == 0U)) {
        LOG_W("Reject work mode %u in cal session", (unsigned)payload[0]);
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        result->resp_len = 0U;
        return;
    }
    
    /* 解析工作模式 */
    mode = (port_mode_t)payload[0];
    
    /* 调用端口控制模块设置工作模式 */
    ret = port_ctrl_set_mode(mode);
    if (ret == 0) {
        /* 根据工作模式控制回路阻抗检测 */
        if (mode == PORT_MODE_LOOP_IMP) {
            /* 回路阻抗模式：按对扫掠或单值口径启动采集 */
            if (loop_imp_begin_measure() != 0) {
                result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
                result->resp_len = 0;
                LOG_E("Failed to start loop impedance measurement");
                return;
            }
        } else {
            /* 其他模式：停止阻抗检测 */
            (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
        }
        cmd_on_meas_mode((uint8_t)mode);
        result->ack_code = ACK_OK;
        result->resp_len = 0;
        LOG_I("Work mode set: %d", mode);
    } else if (ret == -EINVAL) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        result->resp_len = 0U;
        LOG_W("Work mode invalid: %u", (unsigned)payload[0]);
    } else {
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
        result->resp_len = 0;
        LOG_E("Failed to set work mode: ret=%d", ret);
    }
}

/**
 * @brief  处理获取工作模式命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_get_work_mode(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    port_mode_t mode;

    (void)payload;
    if (len != 0U) {
        LOG_W("Get work mode rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    
    /* 获取当前工作模式 */
    mode = port_ctrl_get_mode();
    
    /* 返回当前工作模式（1字节） */
    result->resp_data[0] = (uint8_t)mode;
    result->resp_len = 1U;
    result->ack_code = ACK_OK;
    
    LOG_I("Get work mode: %d", mode);
}

/**
 * @brief  处理端口控制命令（电极位图控制）
 * @param  payload 数据载荷（4字节：电极位图，小端序）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_port_ctrl(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret = 0;
    uint32_t pole_elec_bitmap = 0U;

    if (port_ctrl_is_imp_cal_session_active()) {
        cmd_cal_reject_if_session(result);
        return;
    }
    if ((payload == NULL) || (len != 4U)) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    
    /* 解析电极位图（小端序） */
    pole_elec_bitmap = ((uint32_t)payload[0]) |
                       ((uint32_t)payload[1] << 8U) |
                       ((uint32_t)payload[2] << 16U) |
                       ((uint32_t)payload[3] << 24U);
    LOG_I("Host send bitmap = 0x%08X", pole_elec_bitmap);
    
    /* 保存电极位图 */
    ret = port_ctrl_elec(pole_elec_bitmap);
    if (ret == 0) {
        result->ack_code = ACK_OK;
        result->resp_len = 0;
    } else if (ret == -EINVAL) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        result->resp_len = 0U;
        LOG_W("Electrode bitmap rejected: 0x%08X", pole_elec_bitmap);
    } else {
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
        result->resp_len = 0;
        LOG_E("Failed to control port: ret=%d", ret);
    }
}

/**
 * @brief  处理查询电极位图命令
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，须为 0
 * @param  result 命令处理结果，载荷为 4 字节小端电极位图
 * @retval None
 */
void cmd_handle_get_elec_bitmap(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint32_t bitmap;

    (void)payload;
    if (len != 0U) {
        LOG_W("Get elec bitmap rejected: len=%u", (unsigned)len);
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    bitmap = port_ctrl_get_elec_bitmap();
    result->resp_data[0] = (uint8_t)(bitmap & 0xFFU);
    result->resp_data[1] = (uint8_t)((bitmap >> 8U) & 0xFFU);
    result->resp_data[2] = (uint8_t)((bitmap >> 16U) & 0xFFU);
    result->resp_data[3] = (uint8_t)((bitmap >> 24U) & 0xFFU);
    result->resp_len = 4U;
    result->ack_code = ACK_OK;
    LOG_I("Get elec bitmap: 0x%08X", bitmap);
}

/**
 * @brief  处理设置杆对循环放电使能命令（0x43）
 * @param  payload 数据载荷（1字节：0x00=失能，0x01=使能）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 * @note  仅标测、贴靠测量下可写；回路测量与放电准备下应答 0x12；
 * 使能须满足导管类型合法、拓扑为奇杆对偶杆、位图为合法全通值，否则 0x03。
 */
void cmd_handle_set_pair_cycle(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret;
    uint8_t enable;

    result->resp_len = 0U;

    if ((payload == NULL) || (len != 1U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }

    enable = payload[0];
    if (enable > 1U) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }

    /* 长耗时校准执行中：必须先 0x52 停止 */
    if (g_cal_sub != CMD_CAL_IDLE) {
        result->ack_code = ACK_ERR_BUSY;
        return;
    }
    /* 校准会话内不允许改变放电方案 */
    if (port_ctrl_is_imp_cal_session_active()) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        return;
    }
    /* 回路测量期间冻结（含重复写同值），要失能必须先离开回路测量 */
    if ((port_ctrl_get_mode() == PORT_MODE_LOOP_IMP) ||
        (port_ctrl_get_mode() == PORT_MODE_ABLATION)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        LOG_W("Pair cycle rejected: mode %d", (int)port_ctrl_get_mode());
        return;
    }

    ret = port_ctrl_set_pair_cycle(enable);
    if (ret == 0) {
        result->ack_code = ACK_OK;
    } else if (ret == -EINVAL) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
    } else {
        result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
    }

    LOG_I("Pair cycle set: enable=%u ret=%d ack=0x%02X",
          (unsigned)enable, ret, result->ack_code);
}

/**
 * @brief  处理获取回路阻抗数据命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 * @note  0x43 使能时返回 6 个杆对的值（下标 0~5 = 1-2、2-3、3-4、4-5、5-6、6-1），
 * 失能时返回 1 个并联值。
 */
void cmd_handle_get_loop_imp_data(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    float imp_pair[PORT_PAIR_COUNT];
    float imp_real;
    uint8_t n;

    (void)payload;
    if (len != 0U) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    if ((port_ctrl_get_mode() != PORT_MODE_LOOP_IMP) ||
        (g_cal_sub != CMD_CAL_IDLE) ||
        (cmd_loop_sample_ready() == 0U)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        result->resp_len = 0U;
        LOG_W("Get loop imp rejected: mode abnormal");
        return;
    }

    if (loop_imp_pair_cycle_is_active() != 0U) {
        n = loop_imp_copy_pair_data(imp_pair, (uint8_t)PORT_PAIR_COUNT);
        memcpy(result->resp_data, imp_pair, (size_t)n * sizeof(float));
        result->resp_len = (uint16_t)(n * sizeof(float));
        LOG_I("Get loop imp pairs: %.2f %.2f %.2f %.2f %.2f %.2f Ohm",
              (double)imp_pair[0], (double)imp_pair[1], (double)imp_pair[2],
              (double)imp_pair[3], (double)imp_pair[4], (double)imp_pair[5]);
    } else {
        imp_real = loop_imp_get_data();
        memcpy(result->resp_data, &imp_real, sizeof(float));
        result->resp_len = (uint16_t)sizeof(float);
        LOG_I("Get loop imp data: %.2f Ohm", (double)imp_real);
    }
    result->ack_code = ACK_OK;
}

/**
 * @brief  处理获取贴靠阻抗数据命令
 * @param  payload 数据载荷（未使用）
 * @param  len 数据载荷长度（未使用）
 * @param  result 命令处理结果
 * @retval None
 */
void cmd_handle_get_contact_imp_data(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    if ((port_ctrl_get_mode() != PORT_MODE_CONTACT_IMP) ||
        (g_cal_sub != CMD_CAL_IDLE) ||
        (cmd_contact_sample_ready() == 0U)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        result->resp_len = 0U;
        LOG_W("Get contact imp rejected: mode abnormal");
        return;
    }
    contact_imp_get_data_for_upload(result->resp_data, 24U);
    result->resp_len = 24U;
    result->ack_code = ACK_OK;
    LOG_I("Get contact imp data");
}

/**
 * @brief  处理自检继电器控制命令
 * @param  payload 数据载荷（1 字节：0=断开，1=导通）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 * @note  放电准备下禁止导通；本命令不控制负极板贴靠检测开关
 */
void cmd_handle_ctrl_self_check_relay(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    /* 参数检查：需要4字节 */
    if ((payload == NULL) || (len != 1U)) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }
    if ((payload[0] != 0U) && (payload[0] != 1U)) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        result->resp_len = 0U;
        return;
    }
    if ((payload[0] == 1U) && (port_ctrl_get_mode() == PORT_MODE_ABLATION)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        result->resp_len = 0U;
        return;
    }

    port_ctrl_self_check_relay(*payload);
    result->ack_code = ACK_OK;
    result->resp_len = 0;
    LOG_I("Ctrl selfcheck relay = %d", *payload);
}

/**
 * @brief  处理查询负极板贴靠命令
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，须为 0
 * @param  result 命令处理结果，载荷为两路负极板贴靠状态
 * @retval None
 */
void cmd_handle_get_neg_pad_state(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint8_t ch0_state = 0U;
    uint8_t ch1_state = 0U;

    (void)payload;

    if (len != 0U) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    neg_pad_state_get_current(&ch0_state, &ch1_state);
    result->resp_data[0] = ch0_state;
    result->resp_data[1] = ch1_state;
    result->resp_len = 2U;
    result->ack_code = ACK_OK;

    LOG_I("Get neg pad state: ch0=%d, ch1=%d", ch0_state, ch1_state);
}

/**
 * @brief  处理校准会话进入/退出命令
 * @param  payload 数据载荷（2 字节：控制码 + 校准类型）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 * @note  进入时按校准类型启停回路测量并丢弃旧校准阻抗；退出时恢复进入前测量状态
 */
void cmd_handle_imp_cal_session(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    int ret;
    uint8_t ctrl;
    uint8_t kind;
    uint8_t already;

    result->resp_len = 0U;

    if ((payload == NULL) || (len != 2U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }

    ctrl = payload[0];
    kind = payload[1];

    if ((kind != IMP_CAL_KIND_LOOP) &&
        (kind != IMP_CAL_KIND_CONTACT) &&
        (kind != IMP_CAL_KIND_NEGPAD)) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }

    if (ctrl == IMP_CAL_CTRL_ENTER) {
        already = port_ctrl_is_imp_cal_session_active() ? 1U : 0U;
        if (already == 0U) {
            g_snap_measuring = loop_imp_is_measuring();
        }
        ret = port_ctrl_enter_imp_cal_session(kind);
        if (ret == 0) {
            if ((already == 0U) && (kind == IMP_CAL_KIND_LOOP)) {
                (void)loop_imp_begin_measure();
            } else if ((already == 0U) && (kind != IMP_CAL_KIND_LOOP)) {
                (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
            }
            if (already == 0U) {
                g_fixture_valid = 0U;
            }
            result->ack_code = ACK_OK;
        } else if (ret == -EPERM) {
            result->ack_code = ACK_ERR_MODE_ABNORMAL;
        } else if (ret == -EBUSY) {
            result->ack_code = ACK_ERR_MODE_ABNORMAL;
        } else {
            result->ack_code = ACK_ERR_MODE_ABNORMAL;
        }
    } else if (ctrl == IMP_CAL_CTRL_EXIT) {
        if (!port_ctrl_is_imp_cal_session_active()) {
            result->ack_code = ACK_OK;
        } else if (port_ctrl_get_imp_cal_kind() != kind) {
            result->ack_code = ACK_ERR_INVALID_PARAM;
        } else if (g_cal_sub != CMD_CAL_IDLE) {
            result->ack_code = ACK_ERR_BUSY;
        } else {
            ret = port_ctrl_exit_imp_cal_session();
            g_fixture_valid = 0U;
            cmd_cal_restore_measuring();
            result->ack_code = (ret == 0) ? ACK_OK : ACK_ERR_OPERATE_ABNORMAL;
        }
    } else {
        result->ack_code = ACK_ERR_INVALID_PARAM;
    }

    if (result->ack_code == ACK_OK) {
        LOG_I("Imp cal session ctrl=%u kind=%u", (unsigned)ctrl, (unsigned)kind);
    } else {
        LOG_W("Imp cal session rejected: ctrl=%u kind=%u ack=0x%02X",
              (unsigned)ctrl, (unsigned)kind, result->ack_code);
    }
}

/**
 * @brief  处理写入校准阻抗命令
 * @param  payload 数据载荷（2 字节小端校准阻抗）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果
 * @retval None
 * @note  仅回路阻抗采集校准与贴靠阻抗采集校准需要夹具值；中性电极检测校准不使用本命令
 */
void cmd_handle_set_imp_cal_value(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint16_t cal_value;
    uint8_t kind;

    result->resp_len = 0U;

    if ((payload == NULL) || (len != 2U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }

    if (g_cal_sub != CMD_CAL_IDLE) {
        result->ack_code = ACK_ERR_BUSY;
        return;
    }

    kind = port_ctrl_get_imp_cal_kind();
    if ((kind != IMP_CAL_KIND_LOOP) && (kind != IMP_CAL_KIND_CONTACT)) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        return;
    }

    cal_value = (uint16_t)((uint16_t)payload[0] | ((uint16_t)payload[1] << 8U));

    if (kind == IMP_CAL_KIND_LOOP) {
        if ((cal_value != 0x0000U) && (cal_value != 0xFFFFU)) {
            result->ack_code = ACK_ERR_INVALID_PARAM;
            return;
        }
    } else {
        if ((cal_value < CONTACT_CAL_OHM_MIN) || (cal_value > CONTACT_CAL_OHM_MAX)) {
            result->ack_code = ACK_ERR_INVALID_PARAM;
            return;
        }
    }

    g_fixture_value = cal_value;
    g_fixture_valid = 1U;
    result->ack_code = ACK_OK;
    LOG_I("Imp cal value set: kind=%u value=0x%04X",
          (unsigned)kind, (unsigned)cal_value);
}

/**
 * @brief  处理启动/停止校准命令
 * @param  payload 数据载荷（2 字节：同步字节 + 动作）
 * @param  len 数据载荷长度
 * @param  result 命令处理结果，成功时返回预计耗时
 * @retval None
 * @note  须已处于对应校准会话；回路与贴靠启动前须先写入校准阻抗
 */
void cmd_handle_ctrl_imp_cal(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint8_t sync;
    uint8_t act;
    uint8_t kind;
    int ret;

    result->resp_len = 0U;

    if ((payload == NULL) || (len != 2U)) {
        result->ack_code = ACK_ERR_LEN;
        return;
    }

    sync = payload[0];
    act = payload[1];

    if (cmd_cal_replay_txn(sync, result) != 0U) {
        return;
    }

    if (act == IMP_CAL_ACT_STOP) {
        if (g_cal_sub == CMD_CAL_IDLE) {
            result->ack_code = ACK_ERR_OPERATE_INVALID;
            return;
        }
        if (g_cal_sub == CMD_CAL_WAIT_LOOP) {
            loop_imp_abort_calibration();
        } else if (g_cal_sub == CMD_CAL_WAIT_CONTACT) {
            contact_imp_clear_cal_ack();
        } else {
            neg_pad_abort_calibration();
        }
        g_cal_sub = CMD_CAL_IDLE;
        g_cal_last_result = IMP_CAL_RESULT_ABORT;
        g_cal_ever_started = 1U;
        cmd_cal_fill_texec(result, cmd_cal_texec_ms());
        cmd_cal_store_txn(sync, result);
        cmd_upload_imp_cal_status(IMP_CAL_RESULT_ABORT);
        LOG_W("Imp cal stop");
        return;
    }

    if (act != IMP_CAL_ACT_START) {
        result->ack_code = ACK_ERR_INVALID_PARAM;
        return;
    }

    if (g_cal_sub != CMD_CAL_IDLE) {
        result->ack_code = ACK_ERR_BUSY;
        return;
    }

    kind = port_ctrl_get_imp_cal_kind();
    if (kind == IMP_CAL_KIND_NONE) {
        result->ack_code = ACK_ERR_MODE_ABNORMAL;
        return;
    }

    if (kind == IMP_CAL_KIND_LOOP) {
        if (g_fixture_valid == 0U) {
            result->ack_code = ACK_ERR_OPERATE_INVALID;
            return;
        }
        ret = (int)loop_imp_start_calibration(g_fixture_value);
        if (ret == 0) {
            g_cal_sub = CMD_CAL_WAIT_LOOP;
            g_cal_wait_tick = cmd_cal_get_tick();
            g_cal_ever_started = 1U;
            cmd_cal_fill_texec(result, CMD_CAL_LOOP_TIMEOUT_MS);
            cmd_cal_store_txn(sync, result);
            LOG_I("Imp cal start: loop value=0x%04X", (unsigned)g_fixture_value);
        } else if (ret == -1) {
            result->ack_code = ACK_ERR_BUSY;
        } else if (ret == -2) {
            result->ack_code = ACK_ERR_INVALID_PARAM;
        } else {
            result->ack_code = ACK_ERR_MODE_ABNORMAL;
        }
    } else if (kind == IMP_CAL_KIND_CONTACT) {
        if (g_fixture_valid == 0U) {
            result->ack_code = ACK_ERR_OPERATE_INVALID;
            return;
        }
        ret = contact_imp_send_calibration(g_fixture_value);
        if (ret == 0) {
            g_cal_sub = CMD_CAL_WAIT_CONTACT;
            g_cal_wait_tick = cmd_cal_get_tick();
            g_cal_ever_started = 1U;
            cmd_cal_fill_texec(result, CMD_CAL_CONTACT_TIMEOUT_MS);
            cmd_cal_store_txn(sync, result);
            LOG_I("Imp cal start: contact value=%u", (unsigned)g_fixture_value);
        } else {
            result->ack_code = ACK_ERR_OPERATE_ABNORMAL;
        }
    } else {
        ret = neg_pad_start_calibration();
        if (ret == 0) {
            g_cal_sub = CMD_CAL_WAIT_NEGPAD;
            g_cal_wait_tick = cmd_cal_get_tick();
            g_cal_ever_started = 1U;
            cmd_cal_fill_texec(result, CMD_CAL_NEGPAD_TIMEOUT_MS);
            cmd_cal_store_txn(sync, result);
            LOG_I("Imp cal start: neg pad");
        } else {
            result->ack_code = ACK_ERR_BUSY;
        }
    }
}

/**
 * @brief  处理查询校准结果命令
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，须为 0
 * @param  result 命令处理结果；进行中返回 0x11，否则返回最近一次结果
 * @retval None
 */
void cmd_handle_get_imp_cal_result(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    (void)payload;

    if (len != 0U) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    if (g_cal_ever_started == 0U) {
        LOG_W("Get imp cal result rejected: never started");
        result->ack_code = ACK_ERR_OPERATE_INVALID;
        result->resp_len = 0U;
        return;
    }

    result->ack_code = ACK_OK;
    if (g_cal_sub != CMD_CAL_IDLE) {
        result->resp_data[0] = IMP_CAL_RESULT_BUSY;
    } else {
        result->resp_data[0] = g_cal_last_result;
    }
    result->resp_len = 1U;
    LOG_I("Get imp cal result: 0x%02X", (unsigned)result->resp_data[0]);
}

/**
 * @brief  处理查询校准完成标志命令
 * @param  payload 数据载荷，未使用
 * @param  len 数据载荷长度，须为 0
 * @param  result 命令处理结果，bit0 回路、bit1 贴靠、bit2 中性电极
 * @retval None
 */
void cmd_handle_get_imp_cal_status(const uint8_t *payload, uint16_t len, cmd_result_t *result)
{
    uint8_t flags = 0U;

    (void)payload;

    if (len != 0U) {
        result->ack_code = ACK_ERR_LEN;
        result->resp_len = 0U;
        return;
    }

    if (loop_imp_is_pair_calibrated() != 0U) {
        flags |= 0x01U;
    }
    if (neg_pad_is_contact_calibrated() != 0U) {
        flags |= 0x02U;
    }
    if (neg_pad_is_calibrated() != 0U) {
        flags |= 0x04U;
    }

    result->ack_code = ACK_OK;
    result->resp_data[0] = flags;
    result->resp_len = 1U;
    LOG_I("Get imp cal status: 0x%02X", (unsigned)flags);
}

/**
 * @brief  轮询自检与在途校准：完成、失败或超时后记录结果并主动上传
 * @param  None
 * @retval None
 */
void cmd_handler_calibration_task(void)
{
    cmd_self_check_execute();

    if (g_cal_sub == CMD_CAL_WAIT_LOOP) {
        uint8_t st = loop_imp_get_calibration_state();

        if (st == LOOP_CAL_STATE_DONE) {
            g_cal_last_result = IMP_CAL_RESULT_OK;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_OK);
            loop_imp_clear_calibration_state();
            g_cal_sub = CMD_CAL_IDLE;
        } else if (st == LOOP_CAL_STATE_ERROR) {
            g_cal_last_result = IMP_CAL_RESULT_FAIL;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_FAIL);
            loop_imp_clear_calibration_state();
            g_cal_sub = CMD_CAL_IDLE;
        } else if (cmd_cal_elapsed_ms(g_cal_wait_tick) >= CMD_CAL_LOOP_TIMEOUT_MS) {
            LOG_W("Loop cal timeout");
            loop_imp_abort_calibration();
            g_cal_last_result = IMP_CAL_RESULT_FAIL;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_FAIL);
            g_cal_sub = CMD_CAL_IDLE;
        }
    } else if (g_cal_sub == CMD_CAL_WAIT_CONTACT) {
        uint8_t ack = contact_imp_get_cal_ack();

        if (ack != 0xFFU) {
            if (ack == (uint8_t)ACK_OK) {
                g_cal_last_result = IMP_CAL_RESULT_OK;
                neg_pad_mark_contact_calibrated();
            } else {
                g_cal_last_result = IMP_CAL_RESULT_FAIL;
            }
            cmd_upload_imp_cal_status(g_cal_last_result);
            contact_imp_clear_cal_ack();
            g_cal_sub = CMD_CAL_IDLE;
        } else if (cmd_cal_elapsed_ms(g_cal_wait_tick) >= CMD_CAL_CONTACT_TIMEOUT_MS) {
            LOG_W("Contact cal timeout");
            contact_imp_clear_cal_ack();
            g_cal_last_result = IMP_CAL_RESULT_FAIL;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_FAIL);
            g_cal_sub = CMD_CAL_IDLE;
        }
    } else if (g_cal_sub == CMD_CAL_WAIT_NEGPAD) {
        uint8_t st = neg_pad_get_calibration_state();

        if (st == NEG_PAD_CAL_STATE_DONE) {
            g_cal_last_result = IMP_CAL_RESULT_OK;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_OK);
            neg_pad_clear_calibration_state();
            g_cal_sub = CMD_CAL_IDLE;
        } else if (st == NEG_PAD_CAL_STATE_ERROR) {
            g_cal_last_result = IMP_CAL_RESULT_FAIL;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_FAIL);
            neg_pad_clear_calibration_state();
            g_cal_sub = CMD_CAL_IDLE;
        } else if (cmd_cal_elapsed_ms(g_cal_wait_tick) >= CMD_CAL_NEGPAD_TIMEOUT_MS) {
            LOG_W("Neg pad cal timeout");
            neg_pad_abort_calibration();
            g_cal_last_result = IMP_CAL_RESULT_FAIL;
            cmd_upload_imp_cal_status(IMP_CAL_RESULT_FAIL);
            g_cal_sub = CMD_CAL_IDLE;
        }
    }
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  主动上传校准结果
 * @param  status 校准结果码
 * @retval None
 */
static void cmd_upload_imp_cal_status(uint8_t status)
{
    (void)slave_send_upload_frame(SLAVE_CMD_UPLOAD_IMP_CAL_STATUS, &status, 1U);
    LOG_I("Upload imp cal status: 0x%02X", status);
}

/**
 * @brief  校准会话内拒绝会改写端口现场的命令
 * @param  result 命令处理结果，填入工作模式异常
 * @retval None
 */
static void cmd_cal_reject_if_session(cmd_result_t *result)
{
    result->ack_code = ACK_ERR_MODE_ABNORMAL;
    result->resp_len = 0U;
}

/**
 * @brief  填写成功应答及 2 字节小端预计耗时
 * @param  result 命令处理结果
 * @param  t_ms 预计耗时，单位毫秒
 * @retval None
 */
static void cmd_cal_fill_texec(cmd_result_t *result, uint16_t t_ms)
{
    result->ack_code = ACK_OK;
    result->resp_data[0] = (uint8_t)(t_ms & 0xFFU);
    result->resp_data[1] = (uint8_t)((t_ms >> 8U) & 0xFFU);
    result->resp_len = 2U;
}

/**
 * @brief  按当前校准类型返回预计耗时
 * @param  None
 * @retval 超时时间，单位毫秒
 */
static uint16_t cmd_cal_texec_ms(void)
{
    uint16_t t_ms = CMD_CAL_LOOP_TIMEOUT_MS;
    uint8_t kind = port_ctrl_get_imp_cal_kind();

    if (kind == IMP_CAL_KIND_CONTACT) {
        t_ms = (uint16_t)CMD_CAL_CONTACT_TIMEOUT_MS;
    } else if (kind == IMP_CAL_KIND_NEGPAD) {
        t_ms = (uint16_t)CMD_CAL_NEGPAD_TIMEOUT_MS;
    }
    return t_ms;
}

/**
 * @brief  将本次应答写入指定事务槽，供相同同步字节重放
 * @param  slot 事务槽编号
 * @param  sync 命令同步字节
 * @param  result 本次命令处理结果
 * @retval None
 */
static void cmd_txn_store(uint8_t slot, uint8_t sync, const cmd_result_t *result)
{
    cmd_txn_slot_t *txn;
    uint8_t n;

    if (slot >= TXN_SLOT_COUNT) {
        return;
    }
    txn = &g_txn[slot];
    txn->valid = 1U;
    txn->sync = sync;
    txn->ack = result->ack_code;
    n = (uint8_t)result->resp_len;
    if (n > 2U) {
        n = 2U;
    }
    txn->len = n;
    if (n > 0U) {
        (void)memcpy(txn->data, result->resp_data, n);
    }
}

/**
 * @brief  若同步字节与槽内记录相同则回放上次应答
 * @param  slot 事务槽编号
 * @param  sync 命令同步字节
 * @param  result 用于填回上次应答
 * @retval 1=已重放，0=需按新事务处理
 */
static uint8_t cmd_txn_replay(uint8_t slot, uint8_t sync, cmd_result_t *result)
{
    const cmd_txn_slot_t *txn;

    if (slot >= TXN_SLOT_COUNT) {
        return 0U;
    }
    txn = &g_txn[slot];
    if ((txn->valid == 0U) || (txn->sync != sync)) {
        return 0U;
    }
    result->ack_code = txn->ack;
    result->resp_len = txn->len;
    if (txn->len > 0U) {
        (void)memcpy(result->resp_data, txn->data, txn->len);
    }
    return 1U;
}

/**
 * @brief  将校准控制命令的应答写入校准事务槽
 * @param  sync 命令同步字节
 * @param  result 本次命令处理结果
 * @retval None
 */
static void cmd_cal_store_txn(uint8_t sync, const cmd_result_t *result)
{
    cmd_txn_store(TXN_SLOT_CAL, sync, result);
}

/**
 * @brief  重放校准控制命令的上次应答
 * @param  sync 命令同步字节
 * @param  result 用于填回上次应答
 * @retval 1=已重放，0=需按新事务处理
 */
static uint8_t cmd_cal_replay_txn(uint8_t sync, cmd_result_t *result)
{
    return cmd_txn_replay(TXN_SLOT_CAL, sync, result);
}

/**
 * @brief  校验版本字符串是否为 X.Y.Z 形式
 * @param  text 长度为 CMD_VERSION_LEN 的版本字节
 * @retval 1=合法，0=非法
 */
static uint8_t cmd_version_ok(const uint8_t *text)
{
    uint8_t i;

    for (i = 0U; i < CMD_VERSION_LEN; i++) {
        if ((i & 1U) == 0U) {
            if ((text[i] < (uint8_t)'0') || (text[i] > (uint8_t)'9')) {
                return 0U;
            }
        } else if (text[i] != (uint8_t)'.') {
            return 0U;
        } else {
            /* 分隔点合法 */
        }
    }
    return 1U;
}

/**
 * @brief  校验序列号是否为 SN 加 10 位数字
 * @param  text 长度为 CMD_SN_LEN 的序列号字节
 * @retval 1=合法，0=非法
 */
static uint8_t cmd_sn_ok(const uint8_t *text)
{
    uint8_t i;

    if ((text[0] != (uint8_t)'S') || (text[1] != (uint8_t)'N')) {
        return 0U;
    }
    for (i = 2U; i < CMD_SN_LEN; i++) {
        if ((text[i] < (uint8_t)'0') || (text[i] > (uint8_t)'9')) {
            return 0U;
        }
    }
    return 1U;
}

/**
 * @brief  拷贝 7 字节版本字符串到响应缓冲区
 * @param  dst 目标缓冲区
 * @param  src 源版本字符串
 * @retval None
 */
static void cmd_copy_version7(uint8_t *dst, const char *src)
{
    uint8_t i;

    for (i = 0U; i < CMD_VERSION_LEN; i++) {
        dst[i] = (uint8_t)src[i];
    }
}

/**
 * @brief  工作模式切换后重置回路/贴靠采样就绪窗口
 * @param  mode 新的工作模式
 * @retval None
 */
static void cmd_on_meas_mode(uint8_t mode)
{
    if (mode == (uint8_t)PORT_MODE_LOOP_IMP) {
        g_loop_enter_tick = cmd_cal_get_tick();
        g_loop_ready = 0U;
    } else {
        g_loop_ready = 0U;
    }
    if (mode == (uint8_t)PORT_MODE_CONTACT_IMP) {
        g_contact_enter_tick = cmd_cal_get_tick();
        g_contact_ready = 0U;
    } else {
        g_contact_ready = 0U;
    }
}

/**
 * @brief  判断校准会话内是否允许切换到指定工作模式
 * @param  kind 当前校准类型
 * @param  mode 请求的工作模式
 * @retval 1=允许，0=拒绝
 */
static uint8_t cmd_mode_matches_cal(uint8_t kind, uint8_t mode)
{
    uint8_t match = 0U;

    if (kind == IMP_CAL_KIND_LOOP) {
        match = (mode == (uint8_t)PORT_MODE_LOOP_IMP) ? 1U : 0U;
    } else if (kind == IMP_CAL_KIND_CONTACT) {
        match = (mode == (uint8_t)PORT_MODE_CONTACT_IMP) ? 1U : 0U;
    } else if (kind == IMP_CAL_KIND_NEGPAD) {
        if ((mode == (uint8_t)PORT_MODE_MAPPING) ||
            (mode == (uint8_t)PORT_MODE_CONTACT_IMP) ||
            (mode == (uint8_t)PORT_MODE_LOOP_IMP)) {
            match = 1U;
        }
    } else {
        match = 0U;
    }
    return match;
}

/**
 * @brief  结束自检并记录结果，置位待上传标志
 * @param  result_code 自检结果码
 * @retval None
 */
static void cmd_self_check_finish(uint8_t result_code)
{
    g_sc_result = result_code;
    g_sc_ever = 1U;
    g_sc_phase = 0U;
    g_sc_report = 1U;
    if (result_code == (uint8_t)ACK_OK) {
        LOG_I("Self check pass");
    } else {
        LOG_W("Self check done: 0x%02X", (unsigned)result_code);
    }
}

/**
 * @brief  执行一次系统自检：探测电极端口扩展芯片与回路阻抗测量芯片，并上传结果
 * @param  None
 * @retval None
 */
static void cmd_self_check_execute(void)
{
    int tca_ret;
    int32_t ad_ret;
    uint8_t result_code = ACK_OK;

    if (g_sc_phase != 0U) {
        tca_ret = port_ctrl_probe();
        ad_ret = loop_imp_probe();
        if (tca_ret != 0) {
            LOG_E("Self check TCA6424 fail: %d", tca_ret);
            fault_set(FAULT_CODE_TCA6424);
            result_code = CMD_RESULT_FAIL;
        }
        if (ad_ret != 0) {
            LOG_E("Self check AD5940 fail: %d", (int)ad_ret);
            fault_set(FAULT_CODE_AD5940);
            result_code = CMD_RESULT_FAIL;
        }
        cmd_self_check_finish(result_code);
    }
    if (g_sc_report != 0U) {
        g_sc_report = 0U;
        (void)slave_send_upload_frame(CMD_SELF_CHECK_UPLOAD, &g_sc_result, 1U);
    }
}

/**
 * @brief  退出校准会话后，按进入前快照恢复或停止回路测量
 * @param  None
 * @retval None
 */
static void cmd_cal_restore_measuring(void)
{
    if ((port_ctrl_get_mode() == PORT_MODE_LOOP_IMP) &&
        (g_snap_measuring != 0U)) {
        (void)loop_imp_begin_measure();
    } else {
        (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
    }
}

/**
 * @brief  获取系统 tick（ms）
 * @param  None
 * @retval 返回值
 */
static uint32_t cmd_cal_get_tick(void)
{
    extern uint32_t HAL_GetTick(void);

    return HAL_GetTick();
}

/**
 * @brief  计算自 start_tick 起经过的毫秒数（处理 tick 回绕）
 * @param  start_tick
 * @retval 返回值
 */
static uint32_t cmd_cal_elapsed_ms(uint32_t start_tick)
{
    uint32_t now = cmd_cal_get_tick();

    if (now >= start_tick) {
        return (uint32_t)(now - start_tick);
    }

    return (uint32_t)((0xFFFFFFFFUL - (unsigned long)start_tick) + (unsigned long)now + 1UL);
}

