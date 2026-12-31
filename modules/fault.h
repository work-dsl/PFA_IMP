/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : fault.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-08-24
 * @brief     : 本板设备级故障锁存与上报
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.故障码表、优先级、安全态与 0x11 上报
 *
 *******************************************************************************
 */
#ifndef __FAULT_H__
#define __FAULT_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>

/* Exported types ------------------------------------------------------------*/
typedef enum {
    FAULT_CODE_NONE           = 0x00U, /**< 无故障 */
    FAULT_CODE_SELF_CHECK     = 0x01U, /**< 系统自检失败 */
    FAULT_CODE_TCA6424        = 0x02U, /**< 电极端口扩展芯片故障 */
    FAULT_CODE_AD5940         = 0x03U, /**< 回路阻抗测量芯片故障 */
    FAULT_CODE_CONTACT_RESET  = 0x04U, /**< 贴靠检测板异常复位 */
    FAULT_CODE_CONTACT_LOST   = 0x05U  /**< 贴靠检测板通信丢失 */
} fault_code_t;

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
void fault_init(void);
void fault_set(fault_code_t code);
void fault_clear_contact_lost(void);
fault_code_t fault_get(void);
uint8_t fault_is_error(void);
void fault_on_host_session_ready(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __FAULT_H__ */
