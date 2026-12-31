/**
  ******************************************************************************
  * @file        : port_ctrl.h
  * @author      : ZJY
  * @version     : V1.0
  * @date        : 2025-01-XX
  * @brief       : 端口控制模块头文件
  * @attention   : None
  ******************************************************************************
  * @history     :
  *         V1.0 : 1. 端口模式控制接口
  *                2. 导管选择控制接口
  *                3. 电极位图控制接口
  ******************************************************************************
  */
#ifndef __PORT_CTRL_H__
#define __PORT_CTRL_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/

#include <stdint.h>
#include <stdbool.h>

/* Exported types ------------------------------------------------------------*/

/* 导管类型 */
typedef enum {
    CATH_TYPE_PVI1 = 1,         /* PVI 一代 */
    CATH_TYPE_PVI2,             /* PVI 二代 */
    CATH_TYPE_FOCAL             /* 局灶 */
} cath_type_t;

/* 导管极性 */
typedef enum {
    CATH_POL_A = 1,         /* 负极板-断开, 顶(网)电极极性-负, 1-3-5杆极性-正（三个导管都支持）*/
    CATH_POL_B,             /* 负极板-导通, 顶(网)电极极性-负, 1-3-5杆极性-负（仅PVI2代/局灶）*/
    CATH_POL_C,             /* 负极板-断开, 顶(网)电极极性-正, 1-3-5杆极性-负（仅PVI2代/局灶）*/
    CATH_POL_D,             /* 负极板-断开, 顶(网)电极极性-正, 1-3-5杆极性-正，顶电极可切换（仅PVI2代）*/
    CATH_POL_E = 5          /* 负极板断开，奇杆正，顶电极与偶杆负，顶电极可切换（仅PVI2代） */
} cath_pol_t;

/* 导管：组态预设中的类型与放电拓扑 */
typedef struct {
    cath_type_t type;      /**< 导管类型 */
    cath_pol_t  polarity;  /**< 放电拓扑（导管极性） */
} port_cath_t;

/* 工作模式 */
typedef enum {
    PORT_MODE_MAPPING = 1,      /* 标测 */
    PORT_MODE_CONTACT_IMP,      /* 贴靠阻抗检测 */
    PORT_MODE_LOOP_IMP,         /* 回路阻抗检测 */
    PORT_MODE_ABLATION,         /* 消融 */
} port_mode_t;

/* Exported constants --------------------------------------------------------*/
/* 后续改为使用GPIO控制贴靠继电器 */
#define CONTACT_IMP_USE_GPIO            (0)

/* 模式选择继电器 GPIO 引脚定义 */
#define ECG_MAP_RELAY_PIN_ID            (15)    /* PA15，心电标测继电器 */
#if (CONTACT_IMP_USE_GPIO == 1)
    #define CONTACT_IMP_RELAY_PIN_ID    (2)     /* PA2，贴靠阻抗继电器 */
#endif
#define LOOP_IMP_RELAY_PIN_ID           (3)     /* PA3，回路阻抗继电器 */

/* 极性选择继电器 GPIO 引脚定义 */
#define NEG_PLATE_RELAY_PIN_ID          (35)    /* PC3，负极板继电器 */
#define TOP_WIRE_POL_PIN_ID             (39)    /* PC7，顶（网）电极极性选择 */
#define POLE_POL_SELECT_PIN_ID          (32)    /* PC0，1-3-5电杆极性选择 */

/* 电杆电极开关继电器 GPIO 引脚定义 */
#define TOP_WIRE_PIN_ID                 (34)    /* PC2，顶（网）电极继电器 */

#define SELF_CHECK_RELAY_PIN_ID         (38)    /* PC6，自检继电器 */

/* Exported macros -----------------------------------------------------------*/



/* Exported variables --------------------------------------------------------*/



/* Exported functions --------------------------------------------------------*/

int port_ctrl_init(void);
int port_ctrl_probe(void);
int port_ctrl_select_catheter(port_cath_t catheter);
int port_ctrl_set_mode(port_mode_t mode);
int port_ctrl_elec(uint32_t pole_elec_bitmap);
const port_cath_t *port_ctrl_get_catheter(void);
port_mode_t port_ctrl_get_mode(void);
uint32_t port_ctrl_get_elec_bitmap(void);
void port_ctrl_self_check_relay(uint8_t value);

/* 杆对循环放电 ------------------------------------------------------------*/
/* 杆对数量：环上相邻六对 1-2、2-3、3-4、4-5、5-6、6-1 */
#define PORT_PAIR_COUNT                 (6U)

/**
 * @brief 获取当前导管类型的合法全通位图
 *        PVI一代/PVI二代：6 杆 × 电极 1~3 = 0x0EEEEEE
 *        局灶：6 杆 × 电极 1~2 = 0x0666666
 * @return 位图（顶电极 bit0 恒为 0）；导管类型非法时返回 0
 */
uint32_t port_ctrl_get_legal_all_on_bitmap(void);

/**
 * @brief 使能/失能杆对循环放电
 *        使能须同时满足：导管类型合法、放电拓扑为奇杆对偶杆（CATH_POL_A）、
 *        预设位图等于该导管类型的合法全通值。失能不校验。
 * @param enable 1=使能，0=失能
 * @retval 0 成功
 * @retval -EINVAL 使能条件不满足
 */
int port_ctrl_set_pair_cycle(uint8_t enable);

/**
 * @brief 查询杆对循环放电是否使能
 */
uint8_t port_ctrl_pair_cycle_is_enabled(void);

/**
 * @brief 把电极位图临时收窄到指定杆对（仅在回路测量下生效）
 *        两根杆的全部合法电极导通，其余杆断开，顶电极断开。
 * @param pair_idx 0~5，依次对应 1-2、2-3、3-4、4-5、5-6、6-1
 * @retval 0 成功
 * @retval -EINVAL 未使能或下标非法
 */
int port_ctrl_pair_cycle_apply_pair(uint8_t pair_idx);

/**
 * @brief 取消临时收窄，恢复预设的合法全通位图
 */
int port_ctrl_pair_cycle_restore(void);

/* 校准类型：一次校准会话所标定的对象 */
#define IMP_CAL_KIND_NONE               (0x00U)  /**< 无校准会话 */
#define IMP_CAL_KIND_LOOP               (0x01U)  /**< 回路阻抗采集校准 */
#define IMP_CAL_KIND_CONTACT            (0x02U)  /**< 贴靠阻抗采集校准 */
#define IMP_CAL_KIND_NEGPAD             (0x03U)  /**< 中性电极检测校准 */

int port_ctrl_enter_imp_cal_session(uint8_t kind);
int port_ctrl_exit_imp_cal_session(void);
bool port_ctrl_is_imp_cal_session_active(void);
uint8_t port_ctrl_get_imp_cal_kind(void);
void port_ctrl_disconnect_neg_pad(void);

/**
 * @brief 进入回路阻抗校准硬件状态
 *        - 模式继电器置为回路阻抗配置：port_ctrl_set_mode_relays(0,0,1)
 *        - 极性 GPIO 强制为 CATH_POL_A 参考极性（负极板断开/顶电极负/1-3-5杆正）
 *        - 工作模式置为 PORT_MODE_LOOP_IMP（使 loop_imp_task 能处理 FIFO）
 *        - 强制电极位图 0x1FFFFFE（顶电极断开、1~6 杆全部电杆电极导通），
 *          绕过常规约束直接写硬件
 *        覆盖保持到校准会话退出；0x3A 结束不恢复。
 * @retval 0 成功
 * @retval 负值 失败
 */
int port_ctrl_enter_loop_calibration(void);

/**
 * @brief 清除回路校准覆盖标志（不恢复 0x38 快照）
 * @param p_prev_mode 输出：当前工作模式（可为NULL）
 * @retval 0 成功
 */
int port_ctrl_exit_loop_calibration(port_mode_t *p_prev_mode);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __PORT_CTRL_H__ */

