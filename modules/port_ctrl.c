/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : port_ctrl.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-XX
 * @brief     : 端口控制模块实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1. 实现端口模式控制 2. 实现导管选择控制 3. 实现电极位图控制 4. 重构：分离约束检查与硬件控制
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/

#include "port_ctrl.h"

#include <string.h>

#include "bsp_conf.h"
#include "gpio.h"
#include "tca6424.h"
#include "contact_imp.h"
#include "fault.h"
#include "neg_pad_state.h"
#include <errno-base.h>

#define  LOG_TAG             "port_ctrl"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
#define PORT_BIT(n)                 (1u << (n))  /**< 电极位图第 n 位掩码 */

/* Private macro -------------------------------------------------------------*/

/* 局灶导管：1-6杆的3-4电极必须断开的掩码 */
#define FOCAL_POLE_34_MASK          (0x01999998U)
/* PVI一代导管：1-6杆的4电极必须断开的掩码 */
#define PVI1_POLE_4_MASK            (0x01111110U)

/* 单根杆内合法电极掩码（相对该杆起始位的偏移） */
#define POLE_ELEC_MASK_3            (0x07U)     /* 电极 1~3 */
#define POLE_ELEC_MASK_2            (0x03U)     /* 电极 1~2 */

/* 合法全通位图：顶电极 bit0 = 0，杆电极按导管类型全通 */
#define POLE_ALL_ON_PVI             (0x00EEEEEEU)   /* 6 杆 × 电极 1~3 */
#define POLE_ALL_ON_FOCAL           (0x00666666U)   /* 6 杆 × 电极 1~2 */

/* Private variables ---------------------------------------------------------*/

static tca6424_t tca6424_dev;

/* 电极开关位图（bit0: 顶电极，bit1-bit24: 电杆电极） */
static uint32_t g_current_elec_bitmap = 0x00000000U;
static uint32_t g_preset_elec_bitmap = 0x00000000U;

/* 校准临时选择的导管不能替代主机的 0x30 组态。 */
static bool g_catheter_selected = false;

/* 当前导管信息 */
static port_cath_t g_current_catheter = {
    .type = 0,
    .polarity = 0
};

/* 当前工作模式 */
static port_mode_t g_current_work_mode = 0;

/* 回路阻抗校准硬件状态备份（enter 时保存，exit 时恢复） */
static port_mode_t g_cal_prev_mode = PORT_MODE_MAPPING;
static uint32_t    g_cal_prev_preset_bitmap = 0x00000000U;
static uint8_t     g_cal_active = 0U;

/* 阻抗校准会话（0x38）：快照 + 类型，与回路校准硬件层 g_cal_active 分离 */
static uint8_t     g_session_active = 0U;
static uint8_t     g_session_kind = IMP_CAL_KIND_NONE;
static port_cath_t g_session_cath = {
    .type = (cath_type_t)0,
    .polarity = (cath_pol_t)0
};
static port_mode_t g_session_mode = PORT_MODE_MAPPING;
static uint32_t    g_session_bitmap = 0x00000000U;

/* 杆对循环放电使能标志（RAM，掉电/复位后为失能，不持久化） */
static uint8_t     g_pair_cycle = 0U;

/* 按对采集的临时位图覆盖：仅在回路测量下生效，不改变预设位图 */
static uint8_t     g_sweep_active = 0U;
static uint32_t    g_sweep_bitmap = 0x00000000U;

/* 杆号 → 位图起始位：1杆 bit1、3杆 bit5、5杆 bit9、2杆 bit13、4杆 bit17、6杆 bit21 */
static const uint8_t s_spline_base[7] = {0U, 1U, 13U, 5U, 17U, 9U, 21U};

/* 杆对：环上相邻，下标 0~5 依次对应 1-2、2-3、3-4、4-5、5-6、6-1 */
static const uint8_t s_pair_spline[PORT_PAIR_COUNT][2] = {
    {1U, 2U}, {2U, 3U}, {3U, 4U}, {4U, 5U}, {5U, 6U}, {6U, 1U}
};

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/

static int __set_cath_polarity(void);
static void port_ctrl_apply_neg_pad_relay(void);
static void port_ctrl_set_mode_relays(uint8_t ecg_map, uint8_t contact_imp, uint8_t loop_imp);
static int __apply_elec_bitmap_to_hardware(uint32_t bitmap);
static uint32_t __constrain_bitmap(uint32_t bitmap);
static uint32_t __pair_bitmap(uint8_t pair_idx);

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  探测电极端口扩展芯片是否可访问
 * @param  None
 * @retval 0 成功，负数表示错误码
 */
int port_ctrl_probe(void)
{
    uint32_t cfg = 0U;
    int ret;

    ret = tca6424_read_config(&tca6424_dev, &cfg);
    (void)cfg;
    return ret;
}

/**
 * @brief  初始化端口控制模块
 *        配置模式/极性/自检/顶电极 GPIO，默认全部关闭；
 *        再初始化 TCA6424，预置输出全关并配置为输出。
 *        TCA6424 失败时锁存电极端口扩展芯片故障。
 * @param  None
 * @retval 0 成功，负数表示错误码
 */
int port_ctrl_init(void)
{
    int ret = 0;
    struct i2c_adapter *adap = NULL;
    
    /* 初始化模式继电器控制 */
    gpio_set_mode(ECG_MAP_RELAY_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(ECG_MAP_RELAY_PIN_ID, 1);
#if (CONTACT_IMP_USE_GPIO == 1)
    gpio_set_mode(CONTACT_IMP_RELAY_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(CONTACT_IMP_RELAY_PIN_ID, 1);
#endif
    gpio_set_mode(LOOP_IMP_RELAY_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(LOOP_IMP_RELAY_PIN_ID, 1);
    
    /* 初始化极性选择继电器控制 */
    gpio_set_mode(NEG_PLATE_RELAY_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(NEG_PLATE_RELAY_PIN_ID, 1);
    gpio_set_mode(TOP_WIRE_POL_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(TOP_WIRE_POL_PIN_ID, 1);
    gpio_set_mode(POLE_POL_SELECT_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(POLE_POL_SELECT_PIN_ID, 1);
    
    gpio_set_mode(SELF_CHECK_RELAY_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(SELF_CHECK_RELAY_PIN_ID, 1);
    
    /* 初始化顶(网)电极控制 */
    gpio_set_mode(TOP_WIRE_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(TOP_WIRE_PIN_ID, 1);
    
    /* 初始化电杆电极开关控制 */
    ret = tca6424_init(&tca6424_dev, TCA6424_I2C_ADDR_H, "i2c1",
                       TCA6424_RST_PIN_ID, UINT32_MAX);
    if (ret != 0) {
        LOG_E("tca6424_init fail!");
        fault_set(FAULT_CODE_TCA6424);
        return ret;
    }
    
    /* 预置 TCA6424 输出锁存器全为1（关） */
    ret = tca6424_write_outputs(&tca6424_dev, 0xFFFFFFu);
    if (ret != 0) {
        LOG_E("tca6424_write_outputs fail! ret=%d", ret);
        fault_set(FAULT_CODE_TCA6424);
        return ret;
    }
    
    /* 将TCA6424的端口全部配置为输出模式 */
    ret = tca6424_write_config(&tca6424_dev, 0x00000000u);
    if (ret != 0) {
        LOG_E("tca6424_write_config fail! ret=%d", ret);
        fault_set(FAULT_CODE_TCA6424);
        return ret;
    }
    
    return 0;
}

/**
 * @brief  选择导管类型和极性
 * @param  catheter 导管结构体
 * @retval 0成功，负数表示错误码
 * @note  此函数保存导管信息；顶电极/杆极性 GPIO 由 port_ctrl_set_mode 按工作模式决定。
 * 负极板继电器不由工作模式改写，跟随导管极性（POL_B 导通）。
 * CATH_POL_B 时开启负极板贴靠检测并保持，其它极性关闭检测。
 */
int port_ctrl_select_catheter(port_cath_t catheter)
{
    /* 杆对循环放电使能期间，拓扑必须保持奇杆对偶杆（CATH_POL_A） */
    if ((g_pair_cycle != 0U) && (catheter.polarity != CATH_POL_A)) {
        LOG_W("Catheter rejected during pair cycle: polarity=%d", (int)catheter.polarity);
        return -EINVAL;
    }

    /* 验证导管类型和极性的组合 */
    if (catheter.type == CATH_TYPE_PVI1) {
        /* PVI1仅支持CATH_POL_A（三个导管都支持） */
        if (catheter.polarity != CATH_POL_A) {
            LOG_W("PVI1 catheter polarity error! polarity=%d", catheter.polarity);
            return -EINVAL;
        }
    } else if (catheter.type == CATH_TYPE_PVI2) {
        /* PVI2支持CATH_POL_A（三个导管都支持）、CATH_POL_B、CATH_POL_C、CATH_POL_D、CATH_POL_E */
        if ((catheter.polarity != CATH_POL_A) && 
            (catheter.polarity != CATH_POL_B) && 
            (catheter.polarity != CATH_POL_C) && 
            (catheter.polarity != CATH_POL_D) &&
            (catheter.polarity != CATH_POL_E)) {
            LOG_W("PVI2 catheter polarity error! polarity=%d", catheter.polarity);
            return -EINVAL;
        }
    } else if (catheter.type == CATH_TYPE_FOCAL){
        /* 局灶导管支持CATH_POL_A（三个导管都支持）、CATH_POL_B、CATH_POL_C */
        if ((catheter.polarity != CATH_POL_A) && 
            (catheter.polarity != CATH_POL_B) && 
            (catheter.polarity != CATH_POL_C)) {
            LOG_W("Focal catheter polarity error! polarity=%d", catheter.polarity);
            return -EINVAL;
        }
    } else {
        LOG_W("Catheter type error! type=%d", catheter.type);
        return -EINVAL;
    }
    
    /* 保存当前导管信息 */
    g_current_catheter = catheter;
    if (g_session_active == 0U) {
        g_catheter_selected = true;
    }

    /* 杆对循环放电期间换导管类型：临时覆盖作废，位图按新类型重算为合法全通值 */
    if (g_pair_cycle != 0U) {
        g_sweep_active = 0U;
        g_sweep_bitmap = 0x00000000U;
        g_preset_elec_bitmap = port_ctrl_get_legal_all_on_bitmap();
    }

    /* POL_B（负极板导通）期间持续开启贴靠检测；其它极性关闭 */
    if (g_current_catheter.polarity == CATH_POL_B) {
        neg_pad_state_enable();
    } else {
        neg_pad_state_disable();
    }

    g_preset_elec_bitmap = __constrain_bitmap(g_preset_elec_bitmap);

    (void)port_ctrl_set_mode(g_current_work_mode);
    port_ctrl_apply_neg_pad_relay();
    LOG_I("Catheter changed!");
    
    return 0;
}

/**
 * @brief  设置端口工作模式
 * @param  mode 工作模式
 * @retval 0成功，负数表示错误码
 * @note  在标测模式和贴靠检测模式下，顶电极极性与杆极性 GPIO 强制断开。
 * 负极板继电器不在本函数改写，由导管极性决定。
 */
int port_ctrl_set_mode(port_mode_t mode)
{
    int ret = 0;
    
    /* 模式切换一律取消按对采集的临时位图覆盖 */
    g_sweep_active = 0U;
    g_sweep_bitmap = 0x00000000U;

    /* 根据模式设置继电器和极性GPIO */
    switch (mode) {
    case PORT_MODE_MAPPING:
        port_ctrl_set_mode_relays(1U, 0U, 0U);
        /* 标测：顶电极/杆极性强制断开；负极板继电器不在此改写 */
        gpio_write(TOP_WIRE_POL_PIN_ID, 1U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 1U);
        /* 故障安全态经本分支收敛：杆对循环放电视为失能（离开安全态只能靠复位） */
        if (fault_get() != FAULT_CODE_NONE) {
            g_pair_cycle = 0U;
        }
        /* 标测模式下，电极位图必须为0，直接控制硬件 */
        g_current_work_mode = mode;
        ret = __apply_elec_bitmap_to_hardware(0x00000000U);
        if (ret != 0) {
            LOG_E("Failed to apply electrode bitmap! ret=%d", ret);
            return ret;
        }
        break;
        
    case PORT_MODE_CONTACT_IMP:
        if (g_current_catheter.type == CATH_TYPE_PVI1) {
            LOG_W("PVI1 catheter not support contact imp mode!");
            return -EINVAL;
        }
        port_ctrl_set_mode_relays(0U, 1U, 0U);
        /* 贴靠：顶电极/杆极性强制断开；负极板继电器不在此改写 */
        gpio_write(TOP_WIRE_POL_PIN_ID, 1U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 1U);
        /* 贴靠模式下，电极位图必须为0，直接控制硬件 */
        g_current_work_mode = mode;
        ret = __apply_elec_bitmap_to_hardware(0x00000000U);
        if (ret != 0) {
            LOG_E("Failed to apply electrode bitmap! ret=%d", ret);
            return ret;
        }
        break;
    
    case PORT_MODE_LOOP_IMP:
        port_ctrl_set_mode_relays(0U, 0U, 1U);
        ret = __set_cath_polarity();
        if (ret != 0) {
            LOG_D("__set_cath_polarity errno = %d", ret);
            return ret;
        }
        g_current_work_mode = mode;
        
        /* 应用预设的电极位图（应用约束规则） */
        ret = __apply_elec_bitmap_to_hardware(g_preset_elec_bitmap);
        if (ret != 0) {
            LOG_E("Failed to apply electrode bitmap! ret=%d", ret);
            return ret;
        }
        break;

    case PORT_MODE_ABLATION:
        port_ctrl_set_mode_relays(0U, 0U, 0U);
        ret = __set_cath_polarity();
        if (ret != 0) {
            LOG_D("__set_cath_polarity errno = %d", ret);
            return ret;
        }
        g_current_work_mode = mode;
        
        /* 应用预设的电极位图（应用约束规则） */
        ret = __apply_elec_bitmap_to_hardware(g_preset_elec_bitmap);
        if (ret != 0) {
            LOG_E("Failed to apply electrode bitmap! ret=%d", ret);
            return ret;
        }
        break;

    default:
        return -EINVAL;
    }
    
    return ret;
}

/**
 * @brief  控制电极位图（进行约束检查）
 * @param  pole_elec_bitmap 电极位图
 * @retval 0成功，-EINVAL表示参数不符合约束
 * @details  bit0: 顶(网)电极，使用 GPIO 控制
 * bit1-bit4: 1杆1电极~1杆4电极，映射到TCA6424 P00-P03 (bit0-3)
 * bit5-bit8: 3杆1电极~3杆4电极，映射到TCA6424 P04-P07 (bit4-7)
 * bit9-bit12: 5杆1电极~5杆4电极，映射到TCA6424 P10-P13 (bit8-11)
 * bit13-bit16: 2杆1电极~2杆4电极，映射到TCA6424 P14-P17 (bit12-15)
 * bit17-bit20: 4杆1电极~4杆4电极，映射到TCA6424 P20-P23 (bit16-19)
 * bit21-bit24: 6杆1电极~6杆4电极，映射到TCA6424 P24-P27 (bit20-23)
 * @note  须先选择导管和放电拓扑，位图校验通过后才保存预设值。
 * 在回路阻抗模式和消融模式下，约束检查通过后还会实际应用到硬件。
 * 在其他模式下，仅保存预设值，不控制硬件。
 */
int port_ctrl_elec(uint32_t pole_elec_bitmap)
{
    int ret = 0;
    
    if (!g_catheter_selected) {
        return -EINVAL;
    }

    /* 杆对循环放电使能期间，位图只接受当前导管类型的合法全通值 */
    if (g_pair_cycle != 0U) {
        if (pole_elec_bitmap != port_ctrl_get_legal_all_on_bitmap()) {
            LOG_W("Bitmap rejected during pair cycle: 0x%08X (expect 0x%08X)",
                  pole_elec_bitmap, port_ctrl_get_legal_all_on_bitmap());
            return -EINVAL;
        }
    }

    /* 约束检查 */
    if (__constrain_bitmap(pole_elec_bitmap) != pole_elec_bitmap) {
        /* 约束检查不通过，直接返回 */
        LOG_W("Electrode bitmap violates constraints! bitmap=0x%08X", pole_elec_bitmap);
        return -EINVAL;
    }
    
    /* 约束检查通过，保存预设位图 */
    g_preset_elec_bitmap = pole_elec_bitmap;
    LOG_D("Preset electrode bitmap: 0x%08X (mode=%d)", pole_elec_bitmap, g_current_work_mode);
    
    /* 若在回路阻抗模式和消融模式下，实际应用到硬件 */
    if ((g_current_work_mode == PORT_MODE_LOOP_IMP) || 
        (g_current_work_mode == PORT_MODE_ABLATION)) {
        ret = __apply_elec_bitmap_to_hardware(pole_elec_bitmap);
        if (ret != 0) {
            LOG_E("Failed to apply electrode bitmap to hardware! ret=%d", ret);
            return ret;
        }
    }
    
    return 0;
}

/**
 * @brief  获取当前导管信息
 * @param  None
 * @retval 当前导管信息结构体指针
 */
const port_cath_t *port_ctrl_get_catheter(void)
{
    return &g_current_catheter;
}

/**
 * @brief  获取当前工作模式
 * @param  None
 * @retval 当前工作模式
 */
port_mode_t port_ctrl_get_mode(void)
{
    return g_current_work_mode;
}

/**
 * @brief  控制自检继电器
 *        低电平导通、高电平断开。本命令不改写负极板贴靠检测开关。
 * @param  value 非 0=导通，0=断开
 * @retval None
 */
void port_ctrl_self_check_relay(uint8_t value)
{
    if (value) {
        gpio_write(SELF_CHECK_RELAY_PIN_ID, 0);
    } else {
        gpio_write(SELF_CHECK_RELAY_PIN_ID, 1);
    }
}

/**
 * @brief  读取预设电极位图
 *        返回的是上位机写入的预设值，不是杆对循环放电测量时的临时收窄位图。
 * @param  None
 * @retval 预设电极位图
 */
uint32_t port_ctrl_get_elec_bitmap(void)
{
    return g_preset_elec_bitmap;
}

/**
 * @brief  获取当前导管类型的合法全通位图
 *        PVI 一代/二代：6 杆 × 电极 1~3；局灶：6 杆 × 电极 1~2。
 *        顶电极 bit0 恒为 0。
 * @param  None
 * @retval 位图；导管类型非法时返回 0
 */
uint32_t port_ctrl_get_legal_all_on_bitmap(void)
{
    uint32_t bitmap;

    if ((g_current_catheter.type == CATH_TYPE_PVI1) ||
        (g_current_catheter.type == CATH_TYPE_PVI2)) {
        bitmap = POLE_ALL_ON_PVI;
    } else if (g_current_catheter.type == CATH_TYPE_FOCAL) {
        bitmap = POLE_ALL_ON_FOCAL;
    } else {
        bitmap = 0x00000000U;
    }

    return bitmap;
}

/**
 * @brief  查询杆对循环放电是否使能
 * @param  None
 * @retval 1=使能，0=失能
 */
uint8_t port_ctrl_pair_cycle_is_enabled(void)
{
    return g_pair_cycle;
}

/**
 * @brief  使能或失能杆对循环放电
 *        使能须同时满足：导管类型合法、放电拓扑为奇杆对偶杆（CATH_POL_A）、
 *        预设电极位图等于该导管类型的合法全通值。失能不校验，并取消临时收窄。
 * @param  enable 非 0=使能，0=失能
 * @retval 0 成功
 * @retval -EINVAL 使能条件不满足
 */
int port_ctrl_set_pair_cycle(uint8_t enable)
{
    uint8_t value = (enable != 0U) ? 1U : 0U;

    if (value != 0U) {
        uint32_t legal_all_on = port_ctrl_get_legal_all_on_bitmap();

        if (legal_all_on == 0x00000000U) {
            LOG_W("Pair cycle rejected: catheter type %d invalid", (int)g_current_catheter.type);
            return -EINVAL;
        }
        if (g_current_catheter.polarity != CATH_POL_A) {
            LOG_W("Pair cycle rejected: polarity %d is not odd-vs-even (POL_A)",
                  (int)g_current_catheter.polarity);
            return -EINVAL;
        }
        if (g_preset_elec_bitmap != legal_all_on) {
            LOG_W("Pair cycle rejected: bitmap 0x%08X != legal all-on 0x%08X",
                  g_preset_elec_bitmap, legal_all_on);
            return -EINVAL;
        }
    } else {
        g_sweep_active = 0U;
        g_sweep_bitmap = 0x00000000U;
    }

    g_pair_cycle = value;
    LOG_I("Pair cycle %s", (value != 0U) ? "enabled" : "disabled");
    return 0;
}

/**
 * @brief  把电极位图临时收窄到指定杆对，用于采集该对的杆对回路阻抗
 *        仅在回路测量下由硬件应用路径生效；两根杆的全部合法电极导通，
 *        其余杆与顶电极断开。不改写预设位图。
 * @param  pair_idx 0~5，依次对应 1-2、2-3、3-4、4-5、5-6、6-1
 * @retval 0 成功
 * @retval -EINVAL 未使能或下标非法
 */
int port_ctrl_pair_cycle_apply_pair(uint8_t pair_idx)
{
    uint32_t bitmap;

    if ((g_pair_cycle == 0U) || (pair_idx >= PORT_PAIR_COUNT)) {
        return -EINVAL;
    }

    bitmap = __pair_bitmap(pair_idx);
    if (bitmap == 0x00000000U) {
        return -EINVAL;
    }

    g_sweep_bitmap = bitmap;
    g_sweep_active = 1U;
    LOG_D("Pair %u bitmap=0x%08X", (unsigned)pair_idx, bitmap);

    return __apply_elec_bitmap_to_hardware(bitmap);
}

/**
 * @brief  取消杆对临时收窄，按预设电极位图恢复硬件
 * @param  None
 * @retval 0 成功，负数表示写硬件失败
 */
int port_ctrl_pair_cycle_restore(void)
{
    g_sweep_active = 0U;
    g_sweep_bitmap = 0x00000000U;

    return __apply_elec_bitmap_to_hardware(g_preset_elec_bitmap);
}

/**
 * @brief  进入校准会话并保存当前导管、工作模式与预设电极位图
 *        回路阻抗采集校准切到回路测量；贴靠阻抗采集校准切到贴靠测量；
 *        中性电极检测校准临时切到 PVI 二代 + CATH_POL_B，以导通负极板并开启检测。
 *        放电准备下拒绝进入。同类型重复进入视为成功，不同类型返回忙。
 *        切换失败则回滚快照。
 * @param  kind 校准类型：IMP_CAL_KIND_LOOP / CONTACT / NEGPAD
 * @retval 0 成功
 * @retval -EINVAL 校准类型非法
 * @retval -EPERM 当前为放电准备
 * @retval -EBUSY 已有不同类型的校准会话
 */
int port_ctrl_enter_imp_cal_session(uint8_t kind)
{
    int ret = 0;
    port_cath_t neg_cal_cath;

    if ((kind != IMP_CAL_KIND_LOOP) &&
        (kind != IMP_CAL_KIND_CONTACT) &&
        (kind != IMP_CAL_KIND_NEGPAD)) {
        return -EINVAL;
    }

    if (g_current_work_mode == PORT_MODE_ABLATION) {
        return -EPERM;
    }

    if (g_session_active != 0U) {
        if (g_session_kind == kind) {
            return 0;
        }
        return -EBUSY;
    }

    g_session_cath = g_current_catheter;
    g_session_mode = g_current_work_mode;
    g_session_bitmap = g_preset_elec_bitmap;
    g_session_kind = kind;
    g_session_active = 1U;

    if (kind == IMP_CAL_KIND_LOOP) {
        ret = port_ctrl_set_mode(PORT_MODE_LOOP_IMP);
        port_ctrl_apply_neg_pad_relay();
    } else if (kind == IMP_CAL_KIND_CONTACT) {
        ret = port_ctrl_set_mode(PORT_MODE_CONTACT_IMP);
        port_ctrl_apply_neg_pad_relay();
    } else {
        neg_cal_cath.type = CATH_TYPE_PVI2;
        neg_cal_cath.polarity = CATH_POL_B;
        ret = port_ctrl_select_catheter(neg_cal_cath);
    }

    if (ret != 0) {
        g_session_active = 0U;
        g_session_kind = IMP_CAL_KIND_NONE;
        (void)port_ctrl_select_catheter(g_session_cath);
        (void)port_ctrl_set_mode(g_session_mode);
        (void)port_ctrl_elec(g_session_bitmap);
        port_ctrl_apply_neg_pad_relay();
        LOG_E("Enter cal session kind=%u failed: %d", (unsigned)kind, ret);
        return ret;
    }

    LOG_I("Enter imp cal session kind=%u", (unsigned)kind);
    return 0;
}

/**
 * @brief  退出校准会话并恢复进入前的导管、工作模式与预设电极位图
 *        同时清除回路校准硬件覆盖标志。未处于会话时直接成功。
 * @param  None
 * @retval 0 成功，负数表示恢复过程失败
 */
int port_ctrl_exit_imp_cal_session(void)
{
    int ret;

    if (g_session_active == 0U) {
        return 0;
    }

    g_cal_active = 0U;

    ret = port_ctrl_select_catheter(g_session_cath);
    if (ret == 0) {
        ret = port_ctrl_set_mode(g_session_mode);
    }
    if (ret == 0) {
        ret = port_ctrl_elec(g_session_bitmap);
    }
    port_ctrl_apply_neg_pad_relay();

    g_session_active = 0U;
    g_session_kind = IMP_CAL_KIND_NONE;
    LOG_I("Exit imp cal session, restore mode=%d ret=%d",
          (int)g_session_mode, ret);
    return ret;
}

/**
 * @brief  查询校准会话是否处于活动状态
 * @param  None
 * @retval true=会话进行中，false=无会话
 */
bool port_ctrl_is_imp_cal_session_active(void)
{
    return (g_session_active != 0U) ? true : false;
}

/**
 * @brief  读取当前校准会话的校准类型
 * @param  None
 * @retval 会话进行中返回 IMP_CAL_KIND_*，否则返回 IMP_CAL_KIND_NONE
 */
uint8_t port_ctrl_get_imp_cal_kind(void)
{
    uint8_t kind = IMP_CAL_KIND_NONE;

    if (g_session_active != 0U) {
        kind = g_session_kind;
    }
    return kind;
}

/**
 * @brief  强制断开负极板继电器
 *        供进入安全态时调用，避免 CATH_POL_B 下负极板仍保持导通。
 * @param  None
 * @retval None
 */
void port_ctrl_disconnect_neg_pad(void)
{
    gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
}

/**
 * @brief  进入回路阻抗校准硬件状态
 *        模式继电器切回路(0,0,1) + 极性 GPIO 强制 CATH_POL_A 参考极性
 *        + 工作模式置 LOOP_IMP + 强制电极位图 0x1FFFFFE 绕过约束写硬件。
 *        覆盖保持到 0x38 退出；0x3A 结束不恢复快照。
 * @param  None
 * @retval 返回值
 */
int port_ctrl_enter_loop_calibration(void)
{
    int ret;

    if (g_cal_active != 0U) {
        return 0;
    }

    /* 校准覆盖接管硬件：作废按对采集的临时位图 */
    g_sweep_active = 0U;
    g_sweep_bitmap = 0x00000000U;

    /* 备份当前模式与预设电极位图，便于退出时恢复 */
    g_cal_prev_mode          = g_current_work_mode;
    g_cal_prev_preset_bitmap = g_preset_elec_bitmap;

    /* 步骤1：模式继电器切到回路阻抗（ecg_map=0, contact_imp=0, loop_imp=1） */
    port_ctrl_set_mode_relays(0U, 0U, 1U);

    /* 步骤1.5：强制校准参考极性（CATH_POL_A：负极板断开/顶电极负/1-3-5杆正）。
       不调用 __set_cath_polarity()，避免受 g_current_catheter.polarity 影响，
       保证校准硬件配置固定且对三种导管都安全。 */
    gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
    gpio_write(TOP_WIRE_POL_PIN_ID,    1U);
    gpio_write(POLE_POL_SELECT_PIN_ID, 0U);

    /* 置当前模式为回路阻抗，使 loop_imp_task 的 FIFO 处理生效 */
    g_current_work_mode = PORT_MODE_LOOP_IMP;

    /* 步骤2：强制电极位图 0x1FFFFFE（顶电极断开、1~6 杆全部电杆电极导通），
       绕过常规约束直接写硬件。回路模式下 __apply_elec_bitmap_to_hardware
       使用 g_preset_elec_bitmap，故临时改写 preset 并清零 g_current_elec_bitmap
       触发变更检测。 */
    g_preset_elec_bitmap  = 0x1FFFFFEU;
    g_current_elec_bitmap = 0x00000000U;
    ret = __apply_elec_bitmap_to_hardware(0x1FFFFFEU);
    if (ret != 0) {
        LOG_E("Calibration apply elec bitmap failed: %d", ret);
        /* 失败回滚，避免残留校准配置 */
        g_preset_elec_bitmap = g_cal_prev_preset_bitmap;
        g_current_work_mode  = g_cal_prev_mode;
        return ret;
    }

    g_cal_active = 1U;
    LOG_I("Enter loop calibration: relays(0,0,1) pol(A) elec=0x%08X", 0x1FFFFFEU);
    return 0;
}

/**
 * @brief  退出回路阻抗校准硬件覆盖（不恢复会话前快照，快照由 0x38 退出恢复）
 * @param  p_prev_mode
 * @retval 返回值
 */
int port_ctrl_exit_loop_calibration(port_mode_t *p_prev_mode)
{
    if (p_prev_mode != NULL) {
        *p_prev_mode = g_current_work_mode;
    }

    g_cal_active = 0U;
    LOG_I("Clear loop calibration overlay flag");
    return 0;
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  计算某个杆对对应的电极位图（两根杆的合法电极全通，其余杆与顶电极断开）
 * @param  pair_idx 0~5
 * @retval 位图；导管类型非法时返回 0
 */
static uint32_t __pair_bitmap(uint8_t pair_idx)
{
    uint32_t pole_mask;
    uint32_t bitmap;

    if (pair_idx >= PORT_PAIR_COUNT) {
        return 0x00000000U;
    }

    if (g_current_catheter.type == CATH_TYPE_FOCAL) {
        pole_mask = POLE_ELEC_MASK_2;
    } else if ((g_current_catheter.type == CATH_TYPE_PVI1) ||
               (g_current_catheter.type == CATH_TYPE_PVI2)) {
        pole_mask = POLE_ELEC_MASK_3;
    } else {
        return 0x00000000U;
    }

    bitmap = ((pole_mask) << s_spline_base[s_pair_spline[pair_idx][0]]) |
             ((pole_mask) << s_spline_base[s_pair_spline[pair_idx][1]]);

    return bitmap;
}

/* 切换导管时修正预设，显式写位图时用同一规则检查并拒绝冲突。 */
/**
 * @brief  __constrain_bitmap
 * @param  bitmap
 * @retval 返回值
 */
static uint32_t __constrain_bitmap(uint32_t bitmap)
{
    if (g_current_catheter.type == CATH_TYPE_FOCAL) {
        bitmap &= ~FOCAL_POLE_34_MASK;
    } else if (g_current_catheter.type == CATH_TYPE_PVI1) {
        bitmap &= ~PVI1_POLE_4_MASK;
    }

    switch (g_current_catheter.polarity) {
    case CATH_POL_A:
        return bitmap & ~PORT_BIT(0);
    case CATH_POL_C:
        return bitmap | PORT_BIT(0);
    default:
        /* B、D、E 保留用户设置的顶电极通断状态。 */
        return bitmap;
    }
}

/**
 * @brief  应用电极位图到硬件
 * @param  bitmap 电极位图
 * @retval 0成功，负数表示错误码
 * @note  在标测模式和贴靠模式下，强制位图为0。
 * 在回路阻抗模式和消融模式下，应用预设参数。
 */
static int __apply_elec_bitmap_to_hardware(uint32_t bitmap)
{
    int ret = 0;
    uint32_t final_bitmap = 0U;
    uint32_t pole_bitmap = 0U;
    uint8_t top_wire_state = 0U;
    
    /* 在标测模式和贴靠模式下，强制位图为0 */
    if ((g_current_work_mode == PORT_MODE_MAPPING) || 
        (g_current_work_mode == PORT_MODE_CONTACT_IMP)) {
        final_bitmap = 0x00000000U;
    } else if ((g_current_work_mode == PORT_MODE_LOOP_IMP) || 
               (g_current_work_mode == PORT_MODE_ABLATION)) {
        /* 在回路阻抗模式和消融模式下，直接应用预设参数 */
        final_bitmap = g_preset_elec_bitmap;
        /* 按对采集：回路测量期间把位图临时收窄到当前杆对 */
        if ((g_sweep_active != 0U) &&
            (g_current_work_mode == PORT_MODE_LOOP_IMP)) {
            final_bitmap = g_sweep_bitmap;
        }
    } else {
        LOG_W("Mode not init!");
        return -ENOTSUPP;
    }
    
    /* 如果位图没有变化，直接返回 */
    if (final_bitmap == g_current_elec_bitmap) {
        return 0;
    }
    
    /* 提取顶电极状态（bit0） */
    top_wire_state = (uint8_t)(final_bitmap & 0x01U);
    
    /* 提取电杆电极位图（bit1-bit24） */
    pole_bitmap = (final_bitmap >> 1U) & 0x00FFFFFFU;
    
    /* 控制电杆电极,低电平是开，高电平是关 */
    ret = tca6424_write_outputs(&tca6424_dev, (~pole_bitmap) & 0x00FFFFFFU);
    if (ret != 0) {
        LOG_E("tca6424_write_outputs fail! ret=%d", ret);
        /* 写失败时硬件复位TCA6424并恢复到安全状态（全关） */
        tca6424_reset(&tca6424_dev);
        (void)tca6424_write_outputs(&tca6424_dev, 0x00FFFFFFU);
        (void)tca6424_write_config(&tca6424_dev, 0x00000000U);
        fault_set(FAULT_CODE_TCA6424);
        return ret;
    }
    
    /* 控制顶(网)电极（bit0）,低电平是开，高电平是关 */
    gpio_write(TOP_WIRE_PIN_ID, (uint8_t)(~top_wire_state & 0x01U));
    
    /* 更新保存的位图 */
    g_current_elec_bitmap = final_bitmap;
    
    LOG_I("Applied electrode bitmap to hardware: bitmap=0x%08X", final_bitmap);
    
    return 0;
}

/**
 * @brief  按导管极性改写负极板继电器
 *        CATH_POL_B 时导通，其它极性断开。工作模式不改写该继电器。
 *        回路校准硬件覆盖期间保持校准参考极性（负极板断开），本函数直接返回。
 * @param  None
 * @retval None
 */
static void port_ctrl_apply_neg_pad_relay(void)
{
    if (g_cal_active != 0U) {
        return;
    }

    if (g_current_catheter.polarity == CATH_POL_B) {
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 0U);
    } else {
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
    }
}

/**
 * @brief  设置极性选择继电器GPIO
 * @param  None
 * @retval 0成功，负数表示错误码
 * @note  低电平是开，高电平是关
 * 负极板继电器：断开=1（高电平），导通=0（低电平）
 * 顶(网)电极极性：负=1（高电平），正=0（低电平）
 * 1-3-5电杆极性：正=0（低电平），负=1（高电平）
 */
static int __set_cath_polarity(void)
{
    /* 根据极性设置GPIO（CATH_POL_A三个导管都支持，其他极性根据导管类型支持） */
    if ((g_current_catheter.polarity == CATH_POL_A) ||
        (g_current_catheter.polarity == CATH_POL_E)) {
        /* A 与 E 极性相同，A 断开顶电极，E 由 bit0 控制。 */
        if ((g_current_catheter.polarity == CATH_POL_E) && (g_current_catheter.type != CATH_TYPE_PVI2)) {
            return -EINVAL;
        }
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
        gpio_write(TOP_WIRE_POL_PIN_ID, 1U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 0U);
    } else if (g_current_catheter.polarity == CATH_POL_B) {
        /* CATH_POL_B：负极板-导通, 顶(网)电极极性-负, 1-3-5杆极性-负（仅PVI2代/局灶） */
        if ((g_current_catheter.type != CATH_TYPE_PVI2) && 
            (g_current_catheter.type != CATH_TYPE_FOCAL)) {
            LOG_W("CATH_POL_B only support PVI2/FOCAL! type=%d", g_current_catheter.type);
            return -EINVAL;
        }
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 0U);
        gpio_write(TOP_WIRE_POL_PIN_ID, 1U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 1U);
    } else if (g_current_catheter.polarity == CATH_POL_C) {
        /* CATH_POL_C：负极板-断开, 顶(网)电极极性-正, 1-3-5杆极性-负（仅PVI2代/局灶） */
        if ((g_current_catheter.type != CATH_TYPE_PVI2) && 
            (g_current_catheter.type != CATH_TYPE_FOCAL)) {
            LOG_W("CATH_POL_C only support PVI2/FOCAL! type=%d", g_current_catheter.type);
            return -EINVAL;
        }
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
        gpio_write(TOP_WIRE_POL_PIN_ID, 0U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 1U);
    } else if (g_current_catheter.polarity == CATH_POL_D) {
        /* CATH_POL_D：负极板-断开, 顶(网)电极极性-正, 1-3-5杆极性-正（仅PVI2代） */
        if (g_current_catheter.type != CATH_TYPE_PVI2) {
            LOG_W("CATH_POL_D only support PVI2! type=%d", g_current_catheter.type);
            return -EINVAL;
        }
        gpio_write(NEG_PLATE_RELAY_PIN_ID, 1U);
        gpio_write(TOP_WIRE_POL_PIN_ID, 0U);
        gpio_write(POLE_POL_SELECT_PIN_ID, 0U);
    } else {
        LOG_W("Catheter polarity error! polarity=%d", g_current_catheter.polarity);
        return -EINVAL;
    }
    
    return 0;
}

/**
 * @brief  设置模式继电器GPIO
 * @param  ecg_map ECG_MAP_RELAY_PIN_ID 状态
 * @param  contact_imp CONTACT_IMP_RELAY_PIN_ID 状态（如果启用）
 * @param  loop_imp LOOP_IMP_RELAY_PIN_ID 状态
 * @retval None
 * @note  已处于贴靠模式且本次仍为开启时，不再下发检测启动（0x32）。
 * 贴靠板把 0x32 启动当作重新采集，会复位格泽尔并上报一段 0。
 */
static void port_ctrl_set_mode_relays(uint8_t ecg_map, uint8_t contact_imp, uint8_t loop_imp)
{
    /* 低电平是开，高电平是关 */
    gpio_write(ECG_MAP_RELAY_PIN_ID, (uint8_t)(~ecg_map & 0x01U));
#if (CONTACT_IMP_USE_GPIO == 1)
    gpio_write(CONTACT_IMP_RELAY_PIN_ID, (uint8_t)(~contact_imp & 0x01U));
#else
    /* 通过贴靠检测板应用层控制继电器 */
    (void)contact_imp_ctrl_relay(contact_imp);
    /* 模式在本函数返回后才更新，因此这里读到的仍是切换前的模式 */
    if ((g_current_work_mode == PORT_MODE_CONTACT_IMP) && (contact_imp != 0U)) {
        LOG_D("Skip contact detect restart: already in contact mode");
    } else {
        (void)contact_imp_ctrl_detect(contact_imp);
    }
#endif
    gpio_write(LOOP_IMP_RELAY_PIN_ID, (uint8_t)(~loop_imp & 0x01U));
    LOG_I("port ctrl set mode relays complete!");
}
