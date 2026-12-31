/**
    ******************************************************************************
    * @file        : loop_imp.h
    * @author      : ZJY
    * @version     : V1.0
    * @date        : 2025-01-XX
    * @brief       : 回路阻抗测量模块头文件
    * @attention   : None
    ******************************************************************************
    * @history     :
    *         V1.0 : 1. 回路阻抗测量模块头文件
    ******************************************************************************
    */
#ifndef __LOOP_IMP_H__
#define __LOOP_IMP_H__

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "ad5940.h"
#include "stdio.h"
#include "string.h"
#include "math.h"

/* Exported types ------------------------------------------------------------*/
typedef struct
{
    BoolFlag bParaChanged;        /* Indicate to generate sequence again. */

    uint32_t SeqStartAddr;        /* 初始化序列在 AD5940 SRAM 中的起始地址。用于存储初始化命令序列。  */
    uint32_t MaxSeqLen;           /* 初始化序列的最大长度限制，防止序列超出 SRAM 容量。   */
    uint32_t SeqStartAddrCal;     /* 测量序列在 AD5940 SRAM 中的起始地址。用于存储测量命令序列。 */
    uint32_t MaxSeqLenCal;        /* 测量序列的最大长度限制，防止序列超出 SRAM 容量。 */

    float ImpODR;                 /* 阻抗输出数据率（Output Data Rate），单位 Hz，控制阻抗数据的输出频率。 */
    int32_t NumOfData;            /* 数据采集数量。默认 -1 表示持续采集不停止；设置为正数时，采集到指定数量后停止。 */
    float WuptClkFreq;            /* 唤醒定时器时钟频率（Hz），通常为 32kHz。用于软件校准时钟。 */
    float SysClkFreq;             /* 系统时钟实际频率（Hz），默认 16MHz。用于频率计算和时序控制。 */
    float AdcClkFreq;             /* ADC 时钟实际频率（Hz），默认 16MHz。用于 ADC 采样率计算。 */
    float RcalVal;                /* 校准电阻值（Ω），用于阻抗校准计算。 */

    /* Switch Configuration */
    uint32_t DswitchSel;          /* 开关矩阵 D 端选择 */
    uint32_t PswitchSel;          /* 开关矩阵 P 端选择 */
    uint32_t NswitchSel;          /* 开关矩阵 N 端选择 */
    uint32_t TswitchSel;          /* 开关矩阵 T 端选择 */
    
    uint32_t PwrMod;              /* Control Chip power mode(LP/HP) */
    uint32_t HstiaRtiaSel;        /* Use internal RTIA, select from RTIA_INT_200, RTIA_INT_1K, RTIA_INT_5K, RTIA_INT_10K, RTIA_INT_20K, RTIA_INT_40K, RTIA_INT_80K, RTIA_INT_160K */
    uint32_t ExcitBufGain;        /* Select from  EXCTBUFGAIN_2, EXCTBUFGAIN_0P25 */     
    uint32_t HsDacGain;           /* Select from  HSDACGAIN_1, HSDACGAIN_0P2 */
    uint32_t HsDacUpdateRate;     /* 高速 DAC 更新分频 */
    
    float DacVoltPP;              /* DAC output voltage in mV peak to peak. Maximum value is 800mVpp. Peak to peak voltage  */
    float BiasVolt;               /* The excitation signal is DC+AC. This parameter decides the DC value in mV unit. 0.0mV means no DC bias.*/
    float SinFreq;                /* Frequency of excitation signal */
    uint32_t DftNum;              /* DFT number */
    uint32_t DftSrc;              /* DFT Source */
    BoolFlag HanWinEn;            /* Enable Hanning window */
    uint32_t AdcPgaGain;          /* PGA Gain select from GNPGA_1, GNPGA_1_5, GNPGA_2, GNPGA_4, GNPGA_9 !!! We must ensure signal is in range of +-1.5V which is limited by ADC input stage */   
    uint8_t ADCSinc3Osr;          /* ADC Sinc3 过采样率 */
    uint8_t ADCSinc2Osr;          /* ADC Sinc2 过采样率 */
    uint8_t ADCAvgNum;            /* ADC 平均次数 */
    /* Sweep Function Control */
    uint32_t FifoThresh;           /* FIFO threshold. Should be N*4 */
    float FreqofData;                         /* The frequency of latest data sampled */
    BoolFlag IMPInited;                       /* If the program run firstly, generated sequence commands */
    SEQInfo_Type InitSeqInfo;     /* 初始化序列信息 */
    SEQInfo_Type MeasureSeqInfo;  /* 测量序列信息 */
    BoolFlag StopRequired;          /* After FIFO is ready, stop the measurement sequence */
    uint32_t FifoDataCount;         /* Count how many times impedance have been measured */
}loop_imp_cfg_t;

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/
#define IMPCTRL_START          0   /**< 启动唤醒定时器，开始周期采集 */
#define IMPCTRL_STOPNOW        1   /**< 立即关闭唤醒定时器 */
#define IMPCTRL_STOPSYNC       2   /**< 请求在本轮 FIFO 处理完后停止 */
#define IMPCTRL_GETFREQ        3   /* Get Current frequency of returned data from ISR */
#define IMPCTRL_SHUTDOWN       4   /* Note: shutdown here means turn off everything and put AFE to hibernate mode. The word 'SHUT DOWN' is only used here. */

/* Exported macros -----------------------------------------------------------*/

/* 回路阻抗校准状态（供上层轮询） */
#define LOOP_CAL_STATE_IDLE     (0U)  /**< 空闲 */
#define LOOP_CAL_STATE_RUNNING  (1U)  /**< 正在采集校准样本 */
#define LOOP_CAL_STATE_DONE     (2U)  /**< 本次短路或开路采集完成 */
#define LOOP_CAL_STATE_ERROR    (3U)  /**< 校准失败 */

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
int32_t loop_imp_init(void);
int32_t loop_imp_probe(void);
int32_t loop_imp_isr(void *pBuff, uint32_t *pCount);
int32_t loop_imp_ctrl(uint32_t Command, void *pPara);
void    loop_imp_task(void);
float   loop_imp_get_data(void);

/**
 * @brief 进入回路测量并启动采集
 *        按对扫掠使能时先把位图收窄到第一对并复位轮次；否则按单值并联口径采集。
 * @retval 0 成功，负值失败
 */
int32_t loop_imp_begin_measure(void);

/**
 * @brief 本次回路测量是否处于按对扫掠
 */
uint8_t loop_imp_pair_cycle_is_active(void);

/**
 * @brief 是否已完成至少一个完整杆对轮次（0x36/0x37 的就绪门槛）
 */
uint8_t loop_imp_round_ready(void);

/**
 * @brief 已完成的杆对轮次计数，供 0x37 判断是否有新一轮
 */
uint32_t loop_imp_round_seq(void);

/**
 * @brief 拷贝各杆对的阻抗值
 * @param p_out 输出缓冲区
 * @param max_count 缓冲区最多容纳的 float 数
 * @return 实际写入的数量（不超过 PORT_PAIR_COUNT）
 */
uint8_t loop_imp_copy_pair_data(float *p_out, uint8_t max_count);

/**
 * @brief 启动回路阻抗校准（短路/开路）
 * @param cal_value 校准阻值：0x0000=短路，0xFFFF=开路，其余值非法
 * @retval 0 成功启动
 * @retval -1 校准进行中（忙）
 * @retval -2 校准阻值非法
 * @retval -4 阻抗模块未初始化
 * @retval -5 校准硬件状态切换失败
 * @retval -6 未进入校准会话
 */
int32_t loop_imp_start_calibration(uint16_t cal_value);

/**
 * @brief 获取校准状态
 * @return LOOP_CAL_STATE_* 之一
 */
uint8_t loop_imp_get_calibration_state(void);

/**
 * @brief 清除校准状态（上层读取 DONE/ERROR 后调用，恢复 IDLE）
 */
void loop_imp_clear_calibration_state(void);
uint8_t loop_imp_is_measuring(void);
uint8_t loop_imp_is_pair_calibrated(void);

/**
 * @brief 中止正在进行的回路校准（超时等场景）
 *        停止采集并将状态置为 IDLE；不恢复校准前硬件。
 */
void loop_imp_abort_calibration(void);

/**
 * @brief 校准后台任务（主循环周期调用，处理持久化与恢复采集）
 */
void loop_imp_calibration_task(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __LOOP_IMP_H__ */
