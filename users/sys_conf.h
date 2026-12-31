/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : sys_conf.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-17
 * @brief     : 系统配置
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
#ifndef __SYS_CONF_H__
#define __SYS_CONF_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/

/* Exported define -----------------------------------------------------------*/
#define USING_HW_ATOMIC             /**< 使用硬件关中断实现原子操作 */

#define LOG_BUF_SIZE                (1024)           /**< 日志缓冲区大小 */
#define LOG_GLOBAL_LVL              LOG_LVL_DEBUG    /**< 全局日志级别 */

/**
 * 贴靠检测板桩模式（仅单板测试）：
 *   1 = 不握手、不访问真实贴靠板，贴靠命令立即成功并返回桩数据
 *   0 = 量产/联调，走真实贴靠板通信
 * 量产烧录前必须置 0。
 */
#define CONTACT_BOARD_STUB          (0)

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __SYS_CONF_H__ */

