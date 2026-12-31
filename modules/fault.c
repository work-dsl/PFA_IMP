/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : fault.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-08-24
 * @brief     : 本板设备级故障锁存、安全态与 0x11 上报
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现故障优先级、安全态与握手后补发 0x11
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "fault.h"
#include "custom_slave.h"
#include "proto_custom.h"
#include "port_ctrl.h"

#define  LOG_TAG             "fault"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
#define FAULT_RANK_NONE     (0U)
#define FAULT_RANK_HOSTED   (1U)  /**< 托管从机：0x04/0x05 */
#define FAULT_RANK_LOCAL    (2U)  /**< 本板硬件：0x01~0x03 */

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
static fault_code_t g_fault_code = FAULT_CODE_NONE; /**< 当前锁存的故障码 */
static uint8_t g_session_ready = 0U;               /**< 与上位机握手完成标志 */
static uint8_t g_applying = 0U;                    /**< 正在进入安全态，防止重入 */

/* Exported variables -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/
static uint8_t fault_rank(fault_code_t code);
static void fault_apply_safe_state(void);
static void fault_report_if_ready(void);

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化故障锁存
 * @param  None
 * @retval None
 */
void fault_init(void)
{
    g_fault_code = FAULT_CODE_NONE;
    g_session_ready = 0U;
    g_applying = 0U;
}

/**
 * @brief  置位故障码（只升不降，同档取最新；0x00 忽略）
 * @param  code 故障码
 * @retval None
 */
void fault_set(fault_code_t code)
{
    uint8_t new_rank;
    uint8_t old_rank;
    fault_code_t old_code;

    if (code == FAULT_CODE_NONE) {
        return;
    }

    old_code = g_fault_code;
    old_rank = fault_rank(old_code);
    new_rank = fault_rank(code);

    if (new_rank < old_rank) {
        LOG_D("Fault ignored: 0x%02X below 0x%02X",
              (unsigned)code, (unsigned)old_code);
        return;
    }
    if ((new_rank == old_rank) && (code == old_code)) {
        return;
    }

    g_fault_code = code;
    LOG_E("Fault latched: 0x%02X (was 0x%02X)", (unsigned)code, (unsigned)old_code);

    if (g_applying != 0U) {
        return;
    }

    g_applying = 1U;
    fault_apply_safe_state();
    g_applying = 0U;

    fault_report_if_ready();
}

/**
 * @brief  贴靠板链路建立后清除通信丢失
 * @param  None
 * @retval None
 * @note  仅当当前码为 0x05 时清除。本板硬件故障与贴靠板异常复位保持锁存。
 * 已因 0x05 进入 ERROR 时回到 ACTIVE。0x11 不上报 0x00，由 0x12 读到无故障。
 */
void fault_clear_contact_lost(void)
{
    if (g_fault_code != FAULT_CODE_CONTACT_LOST) {
        return;
    }

    g_fault_code = FAULT_CODE_NONE;
    LOG_I("Contact board linked, fault 0x05 cleared");
    slave_leave_error_state();
}

/**
 * @brief  读取当前锁存故障码
 * @param  None
 * @retval 当前故障码，无故障为 FAULT_CODE_NONE
 */
fault_code_t fault_get(void)
{
    return g_fault_code;
}

/**
 * @brief  本板是否已因故障处于 ERROR
 * @param  None
 * @retval 1=ERROR（已握手且有故障），0=否
 */
uint8_t fault_is_error(void)
{
    if ((g_session_ready != 0U) && (g_fault_code != FAULT_CODE_NONE)) {
        return 1U;
    }
    return 0U;
}

/**
 * @brief  与上位机握手完成后调用：若已锁存故障则进 ERROR 并补发 0x11
 * @param  None
 * @retval None
 */
void fault_on_host_session_ready(void)
{
    g_session_ready = 1U;

    if (g_fault_code == FAULT_CODE_NONE) {
        return;
    }

    LOG_W("Pending fault 0x%02X applied after handshake", (unsigned)g_fault_code);
    slave_enter_error_state();
    fault_apply_safe_state();
    fault_report_if_ready();
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  故障优先级：本板硬件高于托管从机
 * @param  code 故障码
 * @retval 优先级数值，越大越高
 */
static uint8_t fault_rank(fault_code_t code)
{
    uint8_t rank;

    if (code == FAULT_CODE_NONE) {
        rank = FAULT_RANK_NONE;
    } else if ((code == FAULT_CODE_SELF_CHECK) ||
               (code == FAULT_CODE_TCA6424) ||
               (code == FAULT_CODE_AD5940)) {
        rank = FAULT_RANK_LOCAL;
    } else {
        rank = FAULT_RANK_HOSTED;
    }

    return rank;
}

/**
 * @brief  进入安全态：标测、电极全断、停止产品主动上传
 * @param  None
 * @retval None
 */
static void fault_apply_safe_state(void)
{
    (void)port_ctrl_set_mode(PORT_MODE_MAPPING);
    port_ctrl_disconnect_neg_pad();
    slave_enter_error_state();
}

/**
 * @brief  已握手则发送 0x11（载荷为当前故障码）
 * @param  None
 * @retval None
 */
static void fault_report_if_ready(void)
{
    uint8_t payload[1];

    if (g_session_ready == 0U) {
        return;
    }
    if (g_fault_code == FAULT_CODE_NONE) {
        return;
    }

    slave_enter_error_state();
    payload[0] = (uint8_t)g_fault_code;
    (void)slave_send_upload_frame(CMD_FAULT_UPLOAD, payload, 1U);
    LOG_W("Fault report 0x11: code=0x%02X", (unsigned)g_fault_code);
}
