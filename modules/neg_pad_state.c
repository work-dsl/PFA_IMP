/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : neg_pad_state.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-06-16
 * @brief     : 负极板贴靠状态管理实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现基于ADC看门狗的状态检测与变化上报支持
 *       V1.1 : 1.看门狗上限改为 500mV
 *       V1.2 : 1.看门狗下限改为 100mV
 *       V1.3 : 1.状态变化增加确认滤波，抑制阈值抖动导致的重复上报
 *       V1.4 : 1.看门狗阈值改为直接写寄存器，避免在中断里进入 HAL 锁 2.校准上限做范围检查，避免窗口反转后中断连续触发
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "neg_pad_state.h"
#include "bsp_conf.h"
#include "mtd.h"
#include "bsp_flash.h"
#include "crc.h"

#include <stddef.h>
#include <string.h>

#define  LOG_TAG             "neg_pad"
#define  LOG_LVL             3
#include "log.h"

/* Private typedef -----------------------------------------------------------*/
/* Flash 持久化的中性电极检测校准数据 */
typedef struct __attribute__((packed)) {
    uint64_t magic;         /**< 魔术码 */
    uint8_t  neg_valid;     /**< 0xAA=中性电极检测已校准 */
    uint8_t  contact_valid; /**< 0xAA=贴靠阻抗采集已校准（本模块仅代存标志） */
    uint16_t ch0_high;      /**< 通道 0 看门狗上限（ADC 码） */
    uint16_t ch1_high;      /**< 通道 1 看门狗上限（ADC 码） */
    uint16_t crc;           /**< CRC16-MODBUS，覆盖 crc 之前的字段 */
} neg_pad_cal_data_t;

/* 中性电极检测校准采集上下文：按间隔累加开路样本 */
typedef struct {
    uint8_t  state;         /**< NEG_PAD_CAL_STATE_* */
    uint8_t  sample_count;  /**< 已采集样本数 */
    uint32_t sum_ch0;       /**< 通道 0 样本累加 */
    uint32_t sum_ch1;       /**< 通道 1 样本累加 */
    uint32_t last_tick;     /**< 上次采样时刻 */
} neg_pad_cal_ctx_t;

/* 单通道确认滤波：候选状态连续保持后才对外发布 */
typedef struct {
    volatile neg_pad_contact_state_t published; /**< 已对外发布的贴靠档位 */
    volatile neg_pad_contact_state_t pending;   /**< 待确认的候选档位 */
    volatile uint8_t pending_on;                /**< 1=正在确认候选 */
    volatile uint32_t pending_tick;             /**< 候选开始时刻 */
} neg_pad_ch_filt_t;

/* Private define ------------------------------------------------------------*/
#define NEG_PAD_ADC_VREF_MV          (3300U)  /**< ADC 参考电压，mV */
#define NEG_PAD_ADC_FULL_SCALE       (4095U)  /**< 12 位 ADC 满量程 */
/* 看门狗滞回：低于下限判贴靠良好，高于上限判未贴靠；中间区间保持原档 */
#define NEG_PAD_ADC_TH_LOW_MV        (100U)   /**< 贴靠良好进入阈值，mV */
#define NEG_PAD_ADC_TH_HIGH_MV       (500U)   /**< 未贴靠进入阈值默认值，mV */
#define NEG_PAD_ADC_MARGIN_MV        (200U)   /**< 开路均值减去的裕量，mV */
#define NEG_PAD_ADC_MIN_OPEN_MV      (300U)   /**< 开路均值下限，低于此视为未真正开路 */
#define NEG_PAD_CAL_SAMPLE_N         (8U)     /**< 校准平均样本数 */
#define NEG_PAD_CAL_INTERVAL_MS      (50U)    /**< 校准采样间隔 */
#define NEG_PAD_CAL_VALID_FLAG       (0xAAU)  /**< 校准有效标志 */
/* 候选状态需连续保持该时间才对外发布，避免阈值附近抖动重复触发 0x42 */
#define NEG_PAD_STATE_FILTER_MS      (200U)

/* 毫伏换算为 12 位 ADC 码 */
#define NEG_PAD_MV_TO_ADC(mv) \
    ((((uint32_t)(mv)) * (NEG_PAD_ADC_FULL_SCALE)) / (NEG_PAD_ADC_VREF_MV))

#define NEG_PAD_ADC_TH_LOW           (NEG_PAD_MV_TO_ADC(NEG_PAD_ADC_TH_LOW_MV))       /**< 贴靠良好进入阈值（ADC 码） */
#define NEG_PAD_ADC_TH_HIGH_DEFAULT  (NEG_PAD_MV_TO_ADC(NEG_PAD_ADC_TH_HIGH_MV))      /**< 未校准默认上限（ADC 码） */
#define NEG_PAD_ADC_MAX              (4095U)                                         /**< ADC 满量程码 */

extern uint32_t HAL_GetTick(void);
extern struct mtd_info bsp_flash_info;

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
static neg_pad_ch_filt_t g_filt_ch0 = {NEG_PAD_CONTACT_NONE, NEG_PAD_CONTACT_NONE, 0U, 0U}; /**< ADC1 通道滤波 */
static neg_pad_ch_filt_t g_filt_ch1 = {NEG_PAD_CONTACT_NONE, NEG_PAD_CONTACT_NONE, 0U, 0U}; /**< ADC2 通道滤波 */
static volatile uint8_t g_contact_state_changed = 0U; /**< 1=已发布档位相对上次读取有变化 */
static volatile uint8_t g_adc_enabled = 0U;           /**< 1=负极板贴靠检测已开启 */

static uint32_t g_th_high_ch0 = NEG_PAD_ADC_TH_HIGH_DEFAULT; /**< 通道 0 未贴靠上限 */
static uint32_t g_th_high_ch1 = NEG_PAD_ADC_TH_HIGH_DEFAULT; /**< 通道 1 未贴靠上限 */
static uint8_t  g_neg_cal_valid = 0U;      /**< 中性电极检测校准有效标志 */
static uint8_t  g_contact_cal_valid = 0U;  /**< 贴靠阻抗采集校准有效标志 */
static neg_pad_cal_ctx_t g_neg_cal_ctx = {NEG_PAD_CAL_STATE_IDLE, 0U, 0U, 0U, 0U}; /**< 校准采集上下文 */

/* Private function prototypes -----------------------------------------------*/
static void neg_pad_set_awd_thresholds(ADC_HandleTypeDef *hadc,
                                       uint32_t low,
                                       uint32_t high);
static uint8_t neg_pad_th_high_ok(uint32_t th_high);
static uint32_t neg_pad_irq_lock(void);
static void neg_pad_irq_unlock(uint32_t primask);
static void neg_pad_apply_awd(void);
static int neg_pad_cal_load(void);
static int neg_pad_cal_save(void);
static uint32_t neg_pad_elapsed_ms(uint32_t start_tick);
static void neg_pad_ch_filt_reset(neg_pad_ch_filt_t *ch);
static void neg_pad_filter_propose(neg_pad_ch_filt_t *ch, neg_pad_contact_state_t raw);
static uint8_t neg_pad_level_holds(uint32_t adc_val,
                                   uint32_t th_high,
                                   neg_pad_contact_state_t expect);
static void neg_pad_filter_service(neg_pad_ch_filt_t *ch,
                                   ADC_HandleTypeDef *hadc,
                                   uint32_t th_high,
                                   uint8_t ch_id);

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化负极板贴靠状态
 *        复位滤波与校准上下文，尝试从 Flash 加载上限，并把看门狗窗口设为
 *        下限~满量程（等待首次跌破下限才判贴靠良好）。
 * @param  None
 * @retval None
 */
void neg_pad_state_init(void)
{
    neg_pad_ch_filt_reset(&g_filt_ch0);
    neg_pad_ch_filt_reset(&g_filt_ch1);
    g_contact_state_changed = 0U;
    g_adc_enabled = 0U;
    g_th_high_ch0 = NEG_PAD_ADC_TH_HIGH_DEFAULT;
    g_th_high_ch1 = NEG_PAD_ADC_TH_HIGH_DEFAULT;
    g_neg_cal_valid = 0U;
    g_contact_cal_valid = 0U;
    (void)neg_pad_cal_load();

    neg_pad_set_awd_thresholds(&hadc1, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
    neg_pad_set_awd_thresholds(&hadc2, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
}

/**
 * @brief  开启负极板贴靠检测
 *        先按当前上限配置看门狗，再启动 ADC1/ADC2；任一启动失败则停掉两路 ADC。
 *        已开启时直接返回。
 * @param  None
 * @retval None
 */
void neg_pad_state_enable(void)
{
    HAL_StatusTypeDef status1;
    HAL_StatusTypeDef status2;

    if (g_adc_enabled != 0U) {
        return;
    }

    neg_pad_apply_awd();
    status1 = HAL_ADC_Start(&hadc1);
    status2 = HAL_ADC_Start(&hadc2);
    if ((status1 != HAL_OK) || (status2 != HAL_OK)) {
        (void)HAL_ADC_Stop(&hadc1);
        (void)HAL_ADC_Stop(&hadc2);
        LOG_E("ADC start failed: %d %d", (int)status1, (int)status2);
        return;
    }
    g_adc_enabled = 1U;
}

/**
 * @brief  关闭负极板贴靠检测
 *        停止 ADC 后复位滤波并清除变化标志，避免关闭期间残留上报。
 * @param  None
 * @retval None
 */
void neg_pad_state_disable(void)
{
    uint32_t primask;

    if (g_adc_enabled == 0U) {
        return;
    }

    g_adc_enabled = 0U;
    (void)HAL_ADC_Stop(&hadc1);
    (void)HAL_ADC_Stop(&hadc2);

    primask = neg_pad_irq_lock();
    neg_pad_ch_filt_reset(&g_filt_ch0);
    neg_pad_ch_filt_reset(&g_filt_ch1);
    g_contact_state_changed = 0U;
    neg_pad_irq_unlock(primask);
}

/**
 * @brief  负极板贴靠确认滤波任务
 *        检测开启时分别服务两路通道：候选档位保持满 200 ms 且电平仍符合预期才发布。
 * @param  None
 * @retval None
 */
void neg_pad_state_task(void)
{
    if (g_adc_enabled == 0U) {
        return;
    }

    neg_pad_filter_service(&g_filt_ch0, &hadc1, g_th_high_ch0, 0U);
    neg_pad_filter_service(&g_filt_ch1, &hadc2, g_th_high_ch1, 1U);
}

/**
 * @brief  ADC 模拟看门狗回调：按滞回窗口提出候选贴靠档位
 *        低电压（低于下限）判贴靠良好，并把窗口改为 0~上限，等待电压回升；
 *        高电压（高于上限）判未贴靠，并把窗口改回下限~满量程，等待电压回落。
 *        中间区间不改窗口、不提出新候选。候选需经 200 ms 确认滤波后才发布。
 * @param  hadc 触发看门狗的 ADC 句柄
 * @retval None
 */
void neg_pad_state_handle_awd_callback(ADC_HandleTypeDef *hadc)
{
    if ((hadc == NULL) || (g_adc_enabled == 0U)) {
        return;
    }

    if (hadc->Instance == ADC1) {
        uint32_t ch0_val = HAL_ADC_GetValue(&hadc1);

        if (ch0_val < NEG_PAD_ADC_TH_LOW) {
            neg_pad_set_awd_thresholds(&hadc1, 0U, g_th_high_ch0);
            neg_pad_filter_propose(&g_filt_ch0, NEG_PAD_CONTACT_GOOD);
        } else if (ch0_val > g_th_high_ch0) {
            neg_pad_set_awd_thresholds(&hadc1, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
            neg_pad_filter_propose(&g_filt_ch0, NEG_PAD_CONTACT_NONE);
        }
    }

    if (hadc->Instance == ADC2) {
        uint32_t ch1_val = HAL_ADC_GetValue(&hadc2);

        if (ch1_val < NEG_PAD_ADC_TH_LOW) {
            neg_pad_set_awd_thresholds(&hadc2, 0U, g_th_high_ch1);
            neg_pad_filter_propose(&g_filt_ch1, NEG_PAD_CONTACT_GOOD);
        } else if (ch1_val > g_th_high_ch1) {
            neg_pad_set_awd_thresholds(&hadc2, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
            neg_pad_filter_propose(&g_filt_ch1, NEG_PAD_CONTACT_NONE);
        }
    }
}

/**
 * @brief  读取两路已发布的负极板贴靠档位
 * @param  ch0_state 通道 0 输出，可为 NULL
 * @param  ch1_state 通道 1 输出，可为 NULL
 * @retval None
 */
void neg_pad_state_get_current(uint8_t *ch0_state, uint8_t *ch1_state)
{
    uint32_t primask = neg_pad_irq_lock();

    if (ch0_state != NULL) {
        *ch0_state = (uint8_t)g_filt_ch0.published;
    }

    if (ch1_state != NULL) {
        *ch1_state = (uint8_t)g_filt_ch1.published;
    }

    neg_pad_irq_unlock(primask);
}

/**
 * @brief  取出贴靠档位变化标志并读当前已发布值
 * @param  ch0_state 通道 0 输出，可为 NULL
 * @param  ch1_state 通道 1 输出，可为 NULL
 * @retval 1=自上次取出后档位已变化，0=无变化
 */
uint8_t neg_pad_state_fetch_change(uint8_t *ch0_state, uint8_t *ch1_state)
{
    uint8_t changed;
    uint32_t primask = neg_pad_irq_lock();

    changed = g_contact_state_changed;
    g_contact_state_changed = 0U;

    if (ch0_state != NULL) {
        *ch0_state = (uint8_t)g_filt_ch0.published;
    }

    if (ch1_state != NULL) {
        *ch1_state = (uint8_t)g_filt_ch1.published;
    }

    neg_pad_irq_unlock(primask);
    return changed;
}

/**
 * @brief  启动中性电极检测校准
 *        若检测尚未开启则先开启 ADC。随后按 50 ms 间隔采集开路样本。
 * @param  None
 * @retval 0 成功启动
 * @retval -1 校准已在进行，或 ADC 无法开启
 */
int neg_pad_start_calibration(void)
{
    if (g_neg_cal_ctx.state == NEG_PAD_CAL_STATE_RUNNING) {
        return -1;
    }

    if (g_adc_enabled == 0U) {
        neg_pad_state_enable();
        if (g_adc_enabled == 0U) {
            return -1;
        }
    }

    g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_RUNNING;
    g_neg_cal_ctx.sample_count = 0U;
    g_neg_cal_ctx.sum_ch0 = 0U;
    g_neg_cal_ctx.sum_ch1 = 0U;
    g_neg_cal_ctx.last_tick = HAL_GetTick();
    LOG_I("Neg pad cal start");
    return 0;
}

/**
 * @brief  中止正在进行的中性电极检测校准，状态回到空闲
 * @param  None
 * @retval None
 */
void neg_pad_abort_calibration(void)
{
    if (g_neg_cal_ctx.state != NEG_PAD_CAL_STATE_RUNNING) {
        return;
    }

    g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_IDLE;
    LOG_W("Neg pad cal aborted");
}

/**
 * @brief  读取中性电极检测校准状态
 * @param  None
 * @retval NEG_PAD_CAL_STATE_* 之一
 */
uint8_t neg_pad_get_calibration_state(void)
{
    return g_neg_cal_ctx.state;
}

/**
 * @brief  清除中性电极检测校准状态，恢复为空闲
 * @param  None
 * @retval None
 */
void neg_pad_clear_calibration_state(void)
{
    g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_IDLE;
}

/**
 * @brief  中性电极检测校准后台任务
 *        校准进行中时按 50 ms 间隔采样；满 8 点后取平均。
 *        开路均值须高于 300 mV 且高于 200 mV 裕量，否则判失败。
 *        通过后用均值减去 200 mV 作为看门狗上限，写入 Flash 并立即生效。
 * @param  None
 * @retval None
 */
void neg_pad_calibration_task(void)
{
    uint32_t primask;
    uint32_t ch0;
    uint32_t ch1;
    uint32_t avg0;
    uint32_t avg1;
    uint32_t min_open;
    uint32_t margin;

    if (g_neg_cal_ctx.state != NEG_PAD_CAL_STATE_RUNNING) {
        return;
    }

    if (neg_pad_elapsed_ms(g_neg_cal_ctx.last_tick) < NEG_PAD_CAL_INTERVAL_MS) {
        return;
    }

    primask = neg_pad_irq_lock();
    ch0 = HAL_ADC_GetValue(&hadc1);
    ch1 = HAL_ADC_GetValue(&hadc2);
    neg_pad_irq_unlock(primask);

    g_neg_cal_ctx.sum_ch0 += ch0;
    g_neg_cal_ctx.sum_ch1 += ch1;
    g_neg_cal_ctx.sample_count++;
    g_neg_cal_ctx.last_tick = HAL_GetTick();

    if (g_neg_cal_ctx.sample_count < NEG_PAD_CAL_SAMPLE_N) {
        return;
    }

    avg0 = g_neg_cal_ctx.sum_ch0 / NEG_PAD_CAL_SAMPLE_N;
    avg1 = g_neg_cal_ctx.sum_ch1 / NEG_PAD_CAL_SAMPLE_N;
    min_open = NEG_PAD_MV_TO_ADC(NEG_PAD_ADC_MIN_OPEN_MV);
    margin = NEG_PAD_MV_TO_ADC(NEG_PAD_ADC_MARGIN_MV);

    if ((avg0 <= min_open) || (avg1 <= min_open) ||
        (avg0 <= margin) || (avg1 <= margin)) {
        LOG_W("Neg pad cal fail: avg0=%lu avg1=%lu min=%lu",
              (unsigned long)avg0, (unsigned long)avg1, (unsigned long)min_open);
        g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_ERROR;
        return;
    }

    avg0 -= margin;
    avg1 -= margin;
    if ((neg_pad_th_high_ok(avg0) == 0U) || (neg_pad_th_high_ok(avg1) == 0U)) {
        LOG_W("Neg pad cal threshold invalid: high0=%lu high1=%lu",
              (unsigned long)avg0, (unsigned long)avg1);
        g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_ERROR;
        return;
    }

    g_th_high_ch0 = avg0;
    g_th_high_ch1 = avg1;
    g_neg_cal_valid = NEG_PAD_CAL_VALID_FLAG;

    if (neg_pad_cal_save() != 0) {
        LOG_E("Neg pad cal save failed");
        g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_ERROR;
        return;
    }

    neg_pad_apply_awd();
    g_neg_cal_ctx.state = NEG_PAD_CAL_STATE_DONE;
    LOG_I("Neg pad cal done: high0=%lu high1=%lu",
          (unsigned long)g_th_high_ch0, (unsigned long)g_th_high_ch1);
}

/**
 * @brief  中性电极检测是否已校准
 * @param  None
 * @retval 1=已校准，0=未校准
 */
uint8_t neg_pad_is_calibrated(void)
{
    return (g_neg_cal_valid == NEG_PAD_CAL_VALID_FLAG) ? 1U : 0U;
}

/**
 * @brief  贴靠阻抗采集是否已校准（本模块代存的标志）
 * @param  None
 * @retval 1=已校准，0=未校准
 */
uint8_t neg_pad_is_contact_calibrated(void)
{
    return (g_contact_cal_valid == NEG_PAD_CAL_VALID_FLAG) ? 1U : 0U;
}

/**
 * @brief  标记贴靠阻抗采集已校准，并与中性电极检测校准数据一并写入 Flash
 * @param  None
 * @retval None
 */
void neg_pad_mark_contact_calibrated(void)
{
    g_contact_cal_valid = NEG_PAD_CAL_VALID_FLAG;
    if (neg_pad_cal_save() != 0) {
        LOG_E("Contact cal flag save failed");
    }
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  复位单通道确认滤波，发布档位回到未贴靠
 * @param  ch 通道滤波状态
 * @retval None
 */
static void neg_pad_ch_filt_reset(neg_pad_ch_filt_t *ch)
{
    ch->published = NEG_PAD_CONTACT_NONE;
    ch->pending = NEG_PAD_CONTACT_NONE;
    ch->pending_on = 0U;
    ch->pending_tick = 0U;
}

/**
 * @brief  看门狗提出候选档位
 *        与已发布档位相同则取消确认；否则记录候选并开始 200 ms 计时。
 * @param  ch 通道滤波状态
 * @param  raw 本次看门狗判定的档位
 * @retval None
 */
static void neg_pad_filter_propose(neg_pad_ch_filt_t *ch, neg_pad_contact_state_t raw)
{
    if (raw == ch->published) {
        ch->pending_on = 0U;
        return;
    }

    if ((ch->pending_on == 0U) || (ch->pending != raw)) {
        ch->pending = raw;
        ch->pending_on = 1U;
        ch->pending_tick = HAL_GetTick();
    }
}

/**
 * @brief  确认窗口结束时复核当前 ADC 是否仍符合候选档位
 *        贴靠良好要求电压不超过上限；未贴靠要求电压不低于下限。
 * @param  adc_val 当前 ADC 码
 * @param  th_high 该通道未贴靠上限
 * @param  expect 待确认的候选档位
 * @retval 1=电平仍符合候选，0=已回到滞回中间区
 */
static uint8_t neg_pad_level_holds(uint32_t adc_val,
                                   uint32_t th_high,
                                   neg_pad_contact_state_t expect)
{
    if (expect == NEG_PAD_CONTACT_GOOD) {
        return (adc_val <= th_high) ? 1U : 0U;
    }

    return (adc_val >= NEG_PAD_ADC_TH_LOW) ? 1U : 0U;
}

/**
 * @brief  单通道确认滤波服务
 *        候选保持满 200 ms 后复核电平；仍符合则发布并置变化标志，否则丢弃候选。
 * @param  ch 通道滤波状态
 * @param  hadc 该通道 ADC
 * @param  th_high 该通道未贴靠上限
 * @param  ch_id 通道号，仅用于日志
 * @retval None
 */
static void neg_pad_filter_service(neg_pad_ch_filt_t *ch,
                                   ADC_HandleTypeDef *hadc,
                                   uint32_t th_high,
                                   uint8_t ch_id)
{
    uint32_t primask;
    uint32_t adc_val;
    neg_pad_contact_state_t pending;
    uint8_t changed = 0U;
    uint8_t published = 0U;

    primask = neg_pad_irq_lock();
    if (ch->pending_on == 0U) {
        neg_pad_irq_unlock(primask);
        return;
    }

    if (neg_pad_elapsed_ms(ch->pending_tick) < NEG_PAD_STATE_FILTER_MS) {
        neg_pad_irq_unlock(primask);
        return;
    }

    adc_val = HAL_ADC_GetValue(hadc);
    pending = ch->pending;
    if (neg_pad_level_holds(adc_val, th_high, pending) != 0U) {
        if (ch->published != pending) {
            ch->published = pending;
            g_contact_state_changed = 1U;
            changed = 1U;
            published = (uint8_t)pending;
        }
    }
    ch->pending_on = 0U;

    neg_pad_irq_unlock(primask);

    if (changed != 0U) {
        LOG_I("ch%u contact=%u", (unsigned)ch_id, (unsigned)published);
    }
}

/**
 * @brief  把两路看门狗窗口复位为下限~满量程，等待首次跌破下限
 * @param  None
 * @retval None
 */
static void neg_pad_apply_awd(void)
{
    neg_pad_set_awd_thresholds(&hadc1, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
    neg_pad_set_awd_thresholds(&hadc2, NEG_PAD_ADC_TH_LOW, NEG_PAD_ADC_MAX);
}

/**
 * @brief  从 Flash 加载中性电极检测校准数据
 *        魔术码或 CRC 失败则沿用默认上限。上限越界时不采用该组阈值。
 * @param  None
 * @retval 0 成功
 * @retval -1 数据缺失或校验失败
 */
static int neg_pad_cal_load(void)
{
    neg_pad_cal_data_t buf;
    size_t retlen = 0U;
    int ret;

    ret = mtd_read(&bsp_flash_info, (mtd_addr_t)NEG_PAD_CAL_DATA_BASE_ADDR,
                   sizeof(buf), &retlen, (uint8_t *)&buf);
    if ((ret != 0) || (retlen != sizeof(buf)) ||
        (buf.magic != (uint64_t)NEG_PAD_CAL_DATA_MAGIC_NUM)) {
        LOG_W("Cal data absent, use defaults");
        return -1;
    }

    if ((uint16_t)crc16_modbus((const uint8_t *)&buf,
                               offsetof(neg_pad_cal_data_t, crc)) != buf.crc) {
        LOG_W("Cal data CRC mismatch, use defaults");
        return -1;
    }

    g_contact_cal_valid = buf.contact_valid;
    if (buf.neg_valid == NEG_PAD_CAL_VALID_FLAG) {
        if ((neg_pad_th_high_ok(buf.ch0_high) != 0U) &&
            (neg_pad_th_high_ok(buf.ch1_high) != 0U)) {
            g_neg_cal_valid = buf.neg_valid;
            g_th_high_ch0 = buf.ch0_high;
            g_th_high_ch1 = buf.ch1_high;
            LOG_I("Cal loaded: high0=%lu high1=%lu contact=0x%02X",
                  (unsigned long)g_th_high_ch0,
                  (unsigned long)g_th_high_ch1,
                  (unsigned)g_contact_cal_valid);
        } else {
            LOG_W("Cal threshold out of range: high0=%u high1=%u",
                  (unsigned)buf.ch0_high, (unsigned)buf.ch1_high);
        }
    } else {
        LOG_I("Cal loaded: neg invalid, contact=0x%02X",
              (unsigned)g_contact_cal_valid);
    }
    return 0;
}

/**
 * @brief  把中性电极检测校准数据擦写到 Flash
 * @param  None
 * @retval 0 成功
 * @retval 非 0 擦除或写入失败
 */
static int neg_pad_cal_save(void)
{
    neg_pad_cal_data_t buf;
    struct erase_info info;
    size_t retlen = 0U;
    int ret;

    (void)memset(&buf, 0, sizeof(buf));
    buf.magic = (uint64_t)NEG_PAD_CAL_DATA_MAGIC_NUM;
    buf.neg_valid = g_neg_cal_valid;
    buf.contact_valid = g_contact_cal_valid;
    buf.ch0_high = (uint16_t)g_th_high_ch0;
    buf.ch1_high = (uint16_t)g_th_high_ch1;
    buf.crc = (uint16_t)crc16_modbus((const uint8_t *)&buf,
                                     offsetof(neg_pad_cal_data_t, crc));

    info.addr = (mtd_addr_t)NEG_PAD_CAL_DATA_BASE_ADDR;
    info.len = (mtd_addr_t)sizeof(buf);
    ret = mtd_erase(&bsp_flash_info, &info);
    if (ret != 0) {
        return ret;
    }

    ret = mtd_write(&bsp_flash_info, (mtd_addr_t)NEG_PAD_CAL_DATA_BASE_ADDR,
                    sizeof(buf), &retlen, (const uint8_t *)&buf);
    if ((ret != 0) || (retlen != sizeof(buf))) {
        return -1;
    }
    return 0;
}

/**
 * @brief  计算自 start_tick 起经过的毫秒数，处理节拍回绕
 * @param  start_tick 起始节拍
 * @retval 经过的毫秒数
 */
static uint32_t neg_pad_elapsed_ms(uint32_t start_tick)
{
    uint32_t now = HAL_GetTick();

    if (now >= start_tick) {
        return (uint32_t)(now - start_tick);
    }

    return (uint32_t)((0xFFFFFFFFUL - (unsigned long)start_tick) +
                      (unsigned long)now + 1UL);
}

/**
 * @brief  检查看门狗上限是否落在下限之上且不超过满量程
 * @param  th_high 待检查的上限
 * @retval 1=合法，0=窗口会反转或越界
 */
static uint8_t neg_pad_th_high_ok(uint32_t th_high)
{
    uint8_t ok = 0U;

    if ((th_high > NEG_PAD_ADC_TH_LOW) && (th_high <= NEG_PAD_ADC_MAX)) {
        ok = 1U;
    }

    return ok;
}

/**
 * @brief  直接写 ADC 看门狗上下限寄存器，避免在中断里进入 HAL 锁
 * @param  hadc ADC 句柄
 * @param  low 下限
 * @param  high 上限
 * @retval None
 */
static void neg_pad_set_awd_thresholds(ADC_HandleTypeDef *hadc,
                                       uint32_t low,
                                       uint32_t high)
{
    uint32_t primask;

    /* 通道和中断已在 MX_ADC 初始化里打开，运行中只改上下限。
     * HTR/LTR 从下一次转换结束生效，两笔写入保持连续。 */
    primask = neg_pad_irq_lock();
    hadc->Instance->HTR = high;
    hadc->Instance->LTR = low;
    neg_pad_irq_unlock(primask);
}

/**
 * @brief  关闭中断并返回原先的 PRIMASK，供滤波与 ADC 读数互斥
 * @param  None
 * @retval 进入临界区前的 PRIMASK
 */
static uint32_t neg_pad_irq_lock(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

/**
 * @brief  按进入临界区前的 PRIMASK 恢复中断
 * @param  primask neg_pad_irq_lock 的返回值
 * @retval None
 */
static void neg_pad_irq_unlock(uint32_t primask)
{
    if (primask == 0U) {
        __enable_irq();
    }
}
