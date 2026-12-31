/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : loop_imp.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-XX
 * @brief     : 回路阻抗测量模块实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1. 回路阻抗测量序列实现
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "loop_imp.h"
#include "spi.h"
#include "port_ctrl.h"
#include "bsp_conf.h"
#include "mtd.h"
#include "bsp_flash.h"
#include "crc.h"
#include "fault.h"
#include <complex.h>
#include <stddef.h>
#include <math.h>

#define  LOG_TAG             "loop_imp"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
/* Default LPDAC resolution(2.5V internal reference). */
#define DAC12BITVOLT_1LSB   (2200.0f/4095)  /* mV */
#define DAC6BITVOLT_1LSB    (DAC12BITVOLT_1LSB*64)  /* mV */

/* 物理基准 (来自 0Ω 实测) */
#define R_BASE_OFFSET        (1002.0f)
#define SYSTEM_PHASE_OFFSET  (-0.55f)   /* 度 */

/* 校准时单次采集的样本数（取平均后写入 cal_short/cal_open） */
#define LOOP_CAL_SAMPLE_TARGET   (20U)

/* 上传给上位机的回路阻抗钳位值（Ω）：大于此值或小于 0 时钳位 */
#define LOOP_IMP_UPLOAD_LIMIT    (960.0f)

typedef struct {
    float mag;         // 幅值 RzMag
    float phase_deg;   // 相位 RzPhase (度)
} PolarImpedance_t;

typedef struct {
    float real;        // 实部
    float imag;        // 虚部
} Complex_t;

// 最终完整的校准结果结构体
typedef struct {
    float R;           // 真实电阻 (欧姆)
    float X;           // 真实电抗 (欧姆)
    float mag;         // 校准后的总阻抗幅值 (欧姆)
    float phase_deg;   // 校准后的总阻抗相位 (度)
} CalResult_t;

/* Flash 持久化的校准系数结构（32 字节，可被 2/4/8 整除，兼容各系列写粒度） */
typedef struct __attribute__((packed)) {
    uint64_t          magic;       /* 8B  魔术码 */
    uint8_t           short_valid; /* 1B  0xAA=短路已校准 */
    uint8_t           open_valid;  /* 1B  0xAA=开路已校准 */
    PolarImpedance_t  cal_short;   /* 8B  短路校准值 */
    PolarImpedance_t  cal_open;    /* 8B  开路校准值 */
    uint16_t          crc;         /* 2B  CRC16-MODBUS(覆盖前 26 字节) */
    uint8_t           reserved[4]; /* 4B  填充对齐至 32 字节 */
} imp_cal_data_t;

/* 校准有效标志：0xAA 表示对应系数已校准 */
#define IMP_CAL_VALID_FLAG   (0xAAU)

/* 校准采集上下文 */
typedef struct {
    volatile uint8_t state;        /* LOOP_CAL_STATE_* */
    uint8_t  cal_type;             /* 0=短路, 1=开路 */
    uint32_t sample_count;
    float    mag_sum;
    float    phase_sum;            /* 弧度，与 pOut.Phase 一致 */
    uint8_t  measuring_before;     /* 校准前回路测量是否在运行(1=是)，收尾时据此决定是否恢复 */
} loop_cal_ctx_t;

PolarImpedance_t cal_short = {1004.950616,  -0.400728};
PolarImpedance_t cal_open  = {1202.122911, -28.7385059};

/* 校准采集上下文 */
static loop_cal_ctx_t g_cal_ctx = {LOOP_CAL_STATE_IDLE, 0U, 0U, 0.0f, 0.0f, 0U};

/* 校准有效标志（RAM，跟踪本会话校准进度；仅当两者均有效才落 Flash） */
static uint8_t g_cal_short_valid = 0x00U;
static uint8_t g_cal_open_valid  = 0x00U;

/* 回路测量运行标志：loop_imp_ctrl 维护，校准收尾据此决定是否恢复持续采集 */
static uint8_t g_loop_measuring = 0U;

/* 内部 Flash MTD 设备（由 bsp_flash 提供） */
extern struct mtd_info bsp_flash_info;

/* ========================================================================== */

#define APPBUFF_SIZE 512
uint32_t AppBuff[APPBUFF_SIZE];

/* 定义设备 */
static struct spi_device my_spi_device = {
    .name = "ad5940",
    .controller = NULL,
    .max_speed_hz = 10000000U,      /* 16MHz */
    .chip_select = 0U,              /* 硬件CS编号 */
    .mode = SPI_MODE_0 | SPI_MODE_MSB | SPI_MODE_SW_CS | SPI_MODE_4WIRE,
    .bits_per_word = 8U,
    .cs_pin = 4U,
    .controller_data = NULL
};

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* 通道布局：0~5 为杆对，6 为并联值（0x43 失能时的单值口径） */
#define LOOP_IMP_LUMPED_IDX      (PORT_PAIR_COUNT)
#define LOOP_IMP_CH_COUNT        (PORT_PAIR_COUNT + 1U)

/*
 * 上报滤波。校正后幅值在两组静止实测（96 点）里均值约 49.9 Ω、标准差 1.10 Ω，
 * 近似白噪声，单点最大偏离 3.45 Ω；任意连续 4 点的中位数离开均值最多 1.26 Ω。
 * 0.1 Ω 的显示分辨率低于单次不确定度，所以：
 *   前 16 点做平均，显示相对该平均有 0.50 Ω 滞回，通常前几拍就停在一个刻度上；
 *   之后用 α=0.02 的 EWMA 跟踪，估计噪声约 0.11 Ω，到不了 0.50 Ω 的滞回；
 *   估计值在显示某一侧偏离 ≥0.15 Ω 并连续保持 40 点，才更新显示，消化零点几欧的真实变化；
 *   最近 4 点中位数离开显示 ≥2.5 Ω，且各点距该中位数不超过 4 Ω，视为换负载，立刻重钉。
 * 计数按采样点，不按秒。按对扫掠时每对约 1.7 Hz，上述时间约放大 6 倍。
 */
#define LOOP_FILT_SEED_N         (16U)
#define LOOP_FILT_ALPHA          (0.02f)
#define LOOP_FILT_HOLD_OHM       (0.50f)
#define LOOP_FILT_STEP_OHM       (0.10f)
#define LOOP_FILT_GATE_OHM       (8.0f)
#define LOOP_FILT_TRACK_N        (4U)
#define LOOP_FILT_TRACK_OHM      (2.5f)
#define LOOP_FILT_TRACK_DEV      (4.0f)
#define LOOP_FILT_CONFIRM_OHM    (0.15f)
#define LOOP_FILT_CONFIRM_N      (40U)

/* 单通道上报滤波状态：每个杆对一套，并联值一套，互不相干 */
typedef struct {
    float   est;
    float   ui_val;
    float   seed_sum;
    float   recent[LOOP_FILT_TRACK_N];
    uint8_t seed_n;
    uint8_t recent_n;
    uint8_t recent_i;
    int8_t  side;
    uint8_t run;
} loop_ui_filter_t;

/* 各通道的最新阻抗实部（欧姆） */
static float g_imp_bank[LOOP_IMP_CH_COUNT];
static loop_ui_filter_t g_ui_filter[LOOP_IMP_CH_COUNT];

/* 按对扫掠运行状态 */
static uint8_t g_pair_cycle_active = 0U;   /* 本次回路测量是否按对扫掠 */
static uint8_t g_pair_idx = 0U;            /* 当前正在测量的杆对下标 */
static uint8_t g_pair_measured = 0U;       /* 本轮已完成的对数 */
static uint8_t g_round_done = 0U;          /* 至少完成过一轮 */
static uint32_t g_round_seq = 0U;          /* 完成轮次计数，供 0x37 判新轮 */

/*
    Application configuration structure. Specified by user from template.
    The variables are usable in this whole application.
    It includes basic configuration for sequencer generator and application related parameters
*/
loop_imp_cfg_t imp_cfg =
{
    .bParaChanged = bFALSE,

    .SeqStartAddr = 0,
    .MaxSeqLen = 512,
    .SeqStartAddrCal = 0,
    .MaxSeqLenCal = 0,

    .ImpODR = 10,   /* 10 Hz：按对扫掠时一个唤醒周期测一个杆对，六对一轮约 600 ms */
    .NumOfData = -1,
    .SysClkFreq = 16000000.0,
    .WuptClkFreq = 32000.0,
    .AdcClkFreq = 16000000.0,

    .RcalVal = 1000.0,

    .DswitchSel = SWD_CE0,
    .PswitchSel = SWP_RE0,
    .NswitchSel = SWN_SE0,
    .TswitchSel = SWT_DE0,

    .PwrMod = AFEPWR_HP,

    .HstiaRtiaSel = HSTIARTIA_1K,
    .ExcitBufGain = EXCITBUFGAIN_2,
    .HsDacGain = HSDACGAIN_1,
    .HsDacUpdateRate = 7,
    .DacVoltPP = 600.0,
    .BiasVolt = 0.0f,
    .SinFreq = 50000.0, /* 50000Hz */

    .DftNum = DFTNUM_16384,
    .DftSrc = DFTSRC_SINC3,
    .HanWinEn = bTRUE,

    .AdcPgaGain = ADCPGA_2,
    .ADCSinc3Osr = ADCSINC3OSR_2,
    .ADCSinc2Osr = ADCSINC2OSR_22,

    .ADCAvgNum = ADCAVGNUM_16,

    .FifoThresh = 4,
    .IMPInited = bFALSE,
    .StopRequired = bFALSE,
};

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/
static AD5940Err AppIMPSeqCfgGen(void);
static AD5940Err AppIMPSeqMeasureGen(void);
static int32_t AppIMPRegModify(int32_t * const pData, uint32_t *pDataCount);
static int32_t loop_imp_data_process(int32_t * const pData, uint32_t *pDataCount);
static AD5940Err AppADCPgaCal(void);
static AD5940Err AppHSDACCal(void);

static void convert_to_int32(int32_t *pData, uint32_t DataCount);
static void loop_imp_calibration_finalize(void);
static void loop_pair_advance(void);
static float loop_imp_clamp(float imp);

static int imp_cal_load(void);
static int imp_cal_save(void);
static float ui_filter_quantize(float ohms);

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化回路阻抗测量模块
 *        挂接 AD5940 SPI、配置时钟/FIFO/序列器，完成 ADC PGA 与高速 DAC 校准，
 *        生成并执行初始化序列与测量序列，再尝试从 Flash 加载短路/开路校准系数。
 * @param  None
 * @retval 0 成功，负值或 AD5940 错误码表示失败
 */
int32_t loop_imp_init(void)
{
    AD5940Err error = AD5940ERR_OK;
    SEQCfg_Type seq_cfg;
    uint8_t tx_data[] = {0x20, 0x04, 0x00};
    CLKCfg_Type clk_cfg;
    FIFOCfg_Type fifo_cfg;
    AGPIOCfg_Type gpio_cfg;

    error = spi_device_attach(&my_spi_device, "spi1");
    if (error != 0) {
        LOG_E("spi_device_attach errno!");
        return error;
    }
    spi_write(&my_spi_device, tx_data, 3);

    AD5940_MCUResourceInit(0);

    /* Use hardware reset */
    AD5940_HWReset();
    AD5940_Initialize();

    /* 时钟配置 */
    clk_cfg.ADCClkDiv = ADCCLKDIV_1;
    clk_cfg.ADCCLkSrc = ADCCLKSRC_XTAL;
    clk_cfg.SysClkDiv = SYSCLKDIV_1;
    clk_cfg.SysClkSrc = SYSCLKSRC_XTAL;
    clk_cfg.HfOSC32MHzMode = bFALSE;
    clk_cfg.HFOSCEn = bFALSE;
    clk_cfg.HFXTALEn = bTRUE;
    clk_cfg.LFOSCEn = bTRUE;
    AD5940_CLKCfg(&clk_cfg);

    /* Configure FIFO and Sequencer*/
    fifo_cfg.FIFOEn = bFALSE;
    fifo_cfg.FIFOMode = FIFOMODE_FIFO;
    fifo_cfg.FIFOSize = FIFOSIZE_4KB;   /* 4kB for FIFO, The reset 2kB for sequencer */
    fifo_cfg.FIFOSrc = FIFOSRC_DFT;
    fifo_cfg.FIFOThresh = 4;    /* DFT result. One pair for RCAL, another for Rz. One DFT result have real part and imaginary part */
    AD5940_FIFOCfg(&fifo_cfg);
    fifo_cfg.FIFOEn = bTRUE;
    AD5940_FIFOCfg(&fifo_cfg);

    /* Interrupt controller */
    AD5940_INTCCfg(AFEINTC_1, AFEINTSRC_ALLINT, bTRUE);   /* Enable all interrupt in INTC1, so we can check INTC flags */
    AD5940_INTCClrFlag(AFEINTSRC_ALLINT);
    AD5940_INTCCfg(AFEINTC_0, AFEINTSRC_DATAFIFOTHRESH, bTRUE);
    AD5940_INTCClrFlag(AFEINTSRC_ALLINT);
    /* Step4: Reconfigure GPIO */
    gpio_cfg.FuncSet = GP0_INT|GP1_SLEEP|GP2_SYNC;
    gpio_cfg.InputEnSet = 0;
    gpio_cfg.OutputEnSet = AGPIO_Pin0|AGPIO_Pin1|AGPIO_Pin2;
    gpio_cfg.OutVal = 0;
    gpio_cfg.PullEnSet = 0;
    AD5940_AGPIOCfg(&gpio_cfg);
    AD5940_SleepKeyCtrlS(SLPKEY_UNLOCK);  /* Allow AFE to enter sleep mode. */

    if(AD5940_WakeUp(10) > 10)  /* Wakeup AFE by read register, read 10 times at most */
        return AD5940ERR_WAKEUP;  /* Wakeup Failed */

    /* Configure sequencer and stop it */
    seq_cfg.SeqMemSize = SEQMEMSIZE_2KB;  /* 2kB SRAM is used for sequencer, others for data FIFO */
    seq_cfg.SeqBreakEn = bFALSE;
    seq_cfg.SeqIgnoreEn = bTRUE;
    seq_cfg.SeqCntCRCClr = bTRUE;
    seq_cfg.SeqEnable = bFALSE;
    seq_cfg.SeqWrTimer = 0;
    AD5940_SEQCfg(&seq_cfg);

    /* Reconfigure FIFO */
    AD5940_FIFOCtrlS(FIFOSRC_DFT, bFALSE);									/* Disable FIFO firstly */
    fifo_cfg.FIFOEn = bTRUE;
    fifo_cfg.FIFOMode = FIFOMODE_FIFO;
    fifo_cfg.FIFOSize = FIFOSIZE_4KB;                       /* 4kB for FIFO, The reset 2kB for sequencer */
    fifo_cfg.FIFOSrc = FIFOSRC_DFT;
    fifo_cfg.FIFOThresh = imp_cfg.FifoThresh;              /* DFT result. One pair for RCAL, another for Rz. One DFT result have real part and imaginary part */
    AD5940_FIFOCfg(&fifo_cfg);
    AD5940_INTCClrFlag(AFEINTSRC_ALLINT);

    /* 执行ADC PGA校准 */
    error = AppADCPgaCal();
    if(error != AD5940ERR_OK) {
        LOG_E("ADC PGA calibration failed: %d", error);
        return error;
    }

    /* 执行高速DAC校准 */
    error = AppHSDACCal();
    if(error != AD5940ERR_OK) {
        LOG_E("HSDAC calibration failed: %d", error);
        return error;
    }

    /* Start sequence generator */
    /* Initialize sequencer generator */
    AD5940_SEQGenInit(AppBuff, APPBUFF_SIZE);

    /* Generate initialize sequence */
    error = AppIMPSeqCfgGen(); /* Application initialization sequence using either MCU or sequencer */
    if(error != AD5940ERR_OK)
        return error;

    /* Generate measurement sequence */
    error = AppIMPSeqMeasureGen();
    if(error != AD5940ERR_OK)
        return error;

    /* Initialization sequencer  */
    imp_cfg.InitSeqInfo.WriteSRAM = bFALSE;
    AD5940_SEQInfoCfg(&imp_cfg.InitSeqInfo);
    seq_cfg.SeqEnable = bTRUE;
    AD5940_SEQCfg(&seq_cfg);  /* Enable sequencer */
    AD5940_SEQMmrTrig(imp_cfg.InitSeqInfo.SeqId);
    while(AD5940_INTCTestFlag(AFEINTC_1, AFEINTSRC_ENDSEQ) == bFALSE);

    /* Measurement sequence  */
    imp_cfg.MeasureSeqInfo.WriteSRAM = bFALSE;
    AD5940_SEQInfoCfg(&imp_cfg.MeasureSeqInfo);

    seq_cfg.SeqEnable = bTRUE;
    AD5940_SEQCfg(&seq_cfg);  /* Enable sequencer, and wait for trigger */
    AD5940_ClrMCUIntFlag();   /* Clear interrupt flag generated before */

    AD5940_AFEPwrBW(imp_cfg.PwrMod, AFEBW_250KHZ);

    /* 尝试从 Flash 加载校准系数，失败则沿用编译期默认值 */
    (void)imp_cal_load();

    imp_cfg.IMPInited = bTRUE;  /* IMP application has been initialized. */
    return AD5940ERR_OK;
}

/**
 * @brief  控制回路阻抗采集的启停与关闭
 *        START 按 ImpODR 配置唤醒定时器并开始周期测量；
 *        STOPNOW 立即关闭唤醒定时器；STOPSYNC 仅置停止请求，等本轮 FIFO 处理完再生效；
 *        GETFREQ 把当前激励频率写入 pPara；SHUTDOWN 停测后关闭低功耗环并让 AFE 休眠。
 * @param  Command IMPCTRL_* 之一
 * @param  pPara GETFREQ 时为 float*，其余命令可为 NULL
 * @retval 0 成功，负值为 AD5940 错误码
 */
int32_t loop_imp_ctrl(uint32_t Command, void *pPara)
{
  switch (Command)
  {
    case IMPCTRL_START:
    {
      WUPTCfg_Type wupt_cfg;

      if(AD5940_WakeUp(10) > 10)  /* Wakeup AFE by read register, read 10 times at most */
        return AD5940ERR_WAKEUP;  /* Wakeup Failed */
      if(imp_cfg.IMPInited == bFALSE)
        return AD5940ERR_APPERROR;
      /* Start it */
      wupt_cfg.WuptEn = bTRUE;
      wupt_cfg.WuptEndSeq = WUPTENDSEQ_A;
      wupt_cfg.WuptOrder[0] = SEQID_0;
      wupt_cfg.SeqxSleepTime[SEQID_0] = 4;
      wupt_cfg.SeqxWakeupTime[SEQID_0] = (uint32_t)(imp_cfg.WuptClkFreq/imp_cfg.ImpODR)-4;
      AD5940_WUPTCfg(&wupt_cfg);

      imp_cfg.FifoDataCount = 0;  /* restart */
      g_loop_measuring = 1U;      /* 标记测量运行中 */
      break;
    }
    case IMPCTRL_STOPNOW:
    {
      if(AD5940_WakeUp(10) > 10)  /* Wakeup AFE by read register, read 10 times at most */
        return AD5940ERR_WAKEUP;  /* Wakeup Failed */
      /* Start Wupt right now */
      AD5940_WUPTCtrl(bFALSE);
      /* There is chance this operation will fail because sequencer could put AFE back
        to hibernate mode just after waking up. Use STOPSYNC is better. */
      AD5940_WUPTCtrl(bFALSE);
      g_loop_measuring = 0U;      /* 标记测量已停止 */
      break;
    }
    case IMPCTRL_STOPSYNC:
    {
      imp_cfg.StopRequired = bTRUE;
      g_loop_measuring = 0U;      /* 标记测量将停止 */
      break;
    }
    case IMPCTRL_GETFREQ:
      {
        if(pPara == 0)
          return AD5940ERR_PARA;

        *(float*)pPara = imp_cfg.SinFreq;
      }
    break;
    case IMPCTRL_SHUTDOWN:
    {
      loop_imp_ctrl(IMPCTRL_STOPNOW, 0);  /* Stop the measurement if it's running. */
      /* Turn off LPloop related blocks which are not controlled automatically by hibernate operation */
      AFERefCfg_Type aferef_cfg;
      LPLoopCfg_Type lp_loop;
      memset(&aferef_cfg, 0, sizeof(aferef_cfg));
      AD5940_REFCfgS(&aferef_cfg);
      memset(&lp_loop, 0, sizeof(lp_loop));
      AD5940_LPLoopCfgS(&lp_loop);
      AD5940_EnterSleepS();  /* Enter Hibernate */
    }
    break;
    default:
    break;
  }
  return AD5940ERR_OK;
}

/* generated code snnipet */
/**
 * @brief  读取当前回路阻抗激励频率
 * @param  None
 * @retval 激励频率，单位 Hz
 */
float AppIMPGetCurrFreq(void)
{
    return imp_cfg.SinFreq;
}

/* Application initialization */
/**
 * @brief  生成 AD5940 初始化命令序列并写入 SRAM
 *        配置基准、高速环、开关矩阵、波形发生器与 DSP；有直流偏置时再配置低功耗 DAC。
 * @param  None
 * @retval AD5940ERR_OK 成功，其它为序列生成失败
 */
static AD5940Err AppIMPSeqCfgGen(void)
{
    AD5940Err error = AD5940ERR_OK;
    const uint32_t *pSeqCmd;
    uint32_t SeqLen;
    AFERefCfg_Type aferef_cfg;
    HSLoopCfg_Type HsLoopCfg;
    DSPCfg_Type dsp_cfg;
    float sin_freq;

    /* Start sequence generator here */
    AD5940_SEQGenCtrl(bTRUE);

    AD5940_AFECtrlS(AFECTRL_ALL, bFALSE);  /* Init all to disable state */

    aferef_cfg.HpBandgapEn = bTRUE;
    aferef_cfg.Hp1V1BuffEn = bTRUE;
    aferef_cfg.Hp1V8BuffEn = bTRUE;
    aferef_cfg.Disc1V1Cap = bFALSE;
    aferef_cfg.Disc1V8Cap = bFALSE;
    aferef_cfg.Hp1V8ThemBuff = bFALSE;
    aferef_cfg.Hp1V8Ilimit = bFALSE;
    aferef_cfg.Lp1V1BuffEn = bFALSE;
    aferef_cfg.Lp1V8BuffEn = bFALSE;
    /* LP reference control - turn off them to save power*/
    if(imp_cfg.BiasVolt != 0.0f)    /* With bias voltage */
    {
        aferef_cfg.LpBandgapEn = bTRUE;
        aferef_cfg.LpRefBufEn = bTRUE;
    }
    else
    {
        aferef_cfg.LpBandgapEn = bFALSE;
        aferef_cfg.LpRefBufEn = bFALSE;
    }
    aferef_cfg.LpRefBoostEn = bFALSE;
    AD5940_REFCfgS(&aferef_cfg);
    HsLoopCfg.HsDacCfg.ExcitBufGain = imp_cfg.ExcitBufGain;
    HsLoopCfg.HsDacCfg.HsDacGain = imp_cfg.HsDacGain;
    HsLoopCfg.HsDacCfg.HsDacUpdateRate = imp_cfg.HsDacUpdateRate;

    HsLoopCfg.HsTiaCfg.DiodeClose = bFALSE;
    if(imp_cfg.BiasVolt != 0.0f)    /* With bias voltage */
        HsLoopCfg.HsTiaCfg.HstiaBias = HSTIABIAS_VZERO0;
    else
        HsLoopCfg.HsTiaCfg.HstiaBias = HSTIABIAS_1P1;
    HsLoopCfg.HsTiaCfg.HstiaCtia = 31; /* 31pF + 2pF */
    HsLoopCfg.HsTiaCfg.HstiaDeRload = HSTIADERLOAD_OPEN;
    HsLoopCfg.HsTiaCfg.HstiaDeRtia = HSTIADERTIA_OPEN;
    HsLoopCfg.HsTiaCfg.HstiaRtiaSel = imp_cfg.HstiaRtiaSel;

    HsLoopCfg.SWMatCfg.Dswitch = imp_cfg.DswitchSel;
    HsLoopCfg.SWMatCfg.Pswitch = imp_cfg.PswitchSel;
    HsLoopCfg.SWMatCfg.Nswitch = imp_cfg.NswitchSel;
    HsLoopCfg.SWMatCfg.Tswitch = SWT_TRTIA|imp_cfg.TswitchSel;

    HsLoopCfg.WgCfg.WgType = WGTYPE_SIN;
    HsLoopCfg.WgCfg.GainCalEn = bTRUE;
    HsLoopCfg.WgCfg.OffsetCalEn = bTRUE;
    sin_freq = imp_cfg.SinFreq;
    imp_cfg.FreqofData = sin_freq;
    HsLoopCfg.WgCfg.SinCfg.SinFreqWord = AD5940_WGFreqWordCal(sin_freq, imp_cfg.SysClkFreq);
    HsLoopCfg.WgCfg.SinCfg.SinAmplitudeWord = (uint32_t)(imp_cfg.DacVoltPP/800.0f*2047 + 0.5f);
    HsLoopCfg.WgCfg.SinCfg.SinOffsetWord = 0;
    HsLoopCfg.WgCfg.SinCfg.SinPhaseWord = 0;
    AD5940_HSLoopCfgS(&HsLoopCfg);
    if(imp_cfg.BiasVolt != 0.0f)    /* With bias voltage */
    {
        LPDACCfg_Type lpdac_cfg;

        lpdac_cfg.LpdacSel = LPDAC0;
        lpdac_cfg.LpDacVbiasMux = LPDACVBIAS_12BIT; /* Use Vbias to tuning BiasVolt. */
        lpdac_cfg.LpDacVzeroMux = LPDACVZERO_6BIT;  /* Vbias-Vzero = BiasVolt */
        lpdac_cfg.DacData6Bit = 0x40>>1;            /* Set Vzero to middle scale. */
        if(imp_cfg.BiasVolt<-1100.0f) imp_cfg.BiasVolt = -1100.0f + DAC12BITVOLT_1LSB;
        if(imp_cfg.BiasVolt> 1100.0f) imp_cfg.BiasVolt = 1100.0f - DAC12BITVOLT_1LSB;
        lpdac_cfg.DacData12Bit = (uint32_t)((imp_cfg.BiasVolt + 1100.0f)/DAC12BITVOLT_1LSB);
        lpdac_cfg.DataRst = bFALSE;      /* Do not reset data register */
        lpdac_cfg.LpDacSW = LPDACSW_VBIAS2LPPA|LPDACSW_VBIAS2PIN|LPDACSW_VZERO2LPTIA|LPDACSW_VZERO2PIN|LPDACSW_VZERO2HSTIA;
        lpdac_cfg.LpDacRef = LPDACREF_2P5;
        lpdac_cfg.LpDacSrc = LPDACSRC_MMR;      /* Use MMR data, we use LPDAC to generate bias voltage for LPTIA - the Vzero */
        lpdac_cfg.PowerEn = bTRUE;              /* Power up LPDAC */
        AD5940_LPDACCfgS(&lpdac_cfg);
    }
    dsp_cfg.ADCBaseCfg.ADCMuxN = ADCMUXN_HSTIA_N;
    dsp_cfg.ADCBaseCfg.ADCMuxP = ADCMUXP_HSTIA_P;
    dsp_cfg.ADCBaseCfg.ADCPga = imp_cfg.AdcPgaGain;

    memset(&dsp_cfg.ADCDigCompCfg, 0, sizeof(dsp_cfg.ADCDigCompCfg));

    dsp_cfg.ADCFilterCfg.ADCAvgNum = imp_cfg.ADCAvgNum;
    dsp_cfg.ADCFilterCfg.ADCRate = ADCRATE_800KHZ;	/* Tell filter block clock rate of ADC*/
    dsp_cfg.ADCFilterCfg.ADCSinc2Osr = imp_cfg.ADCSinc2Osr;
    dsp_cfg.ADCFilterCfg.ADCSinc3Osr = imp_cfg.ADCSinc3Osr;
    dsp_cfg.ADCFilterCfg.BpNotch = bTRUE;
    dsp_cfg.ADCFilterCfg.BpSinc3 = bFALSE;
    dsp_cfg.ADCFilterCfg.Sinc2NotchEnable = bTRUE;
    dsp_cfg.DftCfg.DftNum = imp_cfg.DftNum;
    dsp_cfg.DftCfg.DftSrc = imp_cfg.DftSrc;
    dsp_cfg.DftCfg.HanWinEn = imp_cfg.HanWinEn;

    memset(&dsp_cfg.StatCfg, 0, sizeof(dsp_cfg.StatCfg));
    AD5940_DSPCfgS(&dsp_cfg);

    /* Enable all of them. They are automatically turned off during hibernate mode to save power */
    if(imp_cfg.BiasVolt == 0.0f)
        AD5940_AFECtrlS(AFECTRL_HSTIAPWR|AFECTRL_INAMPPWR|AFECTRL_EXTBUFPWR|\
                        AFECTRL_WG|AFECTRL_DACREFPWR|AFECTRL_HSDACPWR|\
                        AFECTRL_SINC2NOTCH, bTRUE);
    else
        AD5940_AFECtrlS(AFECTRL_HSTIAPWR|AFECTRL_INAMPPWR|AFECTRL_EXTBUFPWR|\
                        AFECTRL_WG|AFECTRL_DACREFPWR|AFECTRL_HSDACPWR|\
                        AFECTRL_SINC2NOTCH|AFECTRL_DCBUFPWR, bTRUE);
    /* Sequence end. */
    AD5940_SEQGenInsert(SEQ_STOP()); /* Add one extra command to disable sequencer for initialization sequence because we only want it to run one time. */

    /* Stop here */
    error = AD5940_SEQGenFetchSeq(&pSeqCmd, &SeqLen);
    AD5940_SEQGenCtrl(bFALSE); /* Stop sequencer generator */
    if(error == AD5940ERR_OK)
    {
        imp_cfg.InitSeqInfo.SeqId = SEQID_1;
        imp_cfg.InitSeqInfo.SeqRamAddr = imp_cfg.SeqStartAddr;
        imp_cfg.InitSeqInfo.pSeqCmd = pSeqCmd;
        imp_cfg.InitSeqInfo.SeqLen = SeqLen;
        /* Write command to SRAM */
        AD5940_SEQCmdWrite(imp_cfg.InitSeqInfo.SeqRamAddr, pSeqCmd, SeqLen);
    }
    else
        return error; /* Error */

    return AD5940ERR_OK;
}

/**
 * @brief  生成单次回路阻抗测量序列并写入 SRAM
 *        先切到内部校准电阻 RCAL 做 DFT，再切到外部被测阻抗做 DFT，
 *        两次结果进入 FIFO；序列结束让 AFE 休眠，等待下一次唤醒。
 * @param  None
 * @retval AD5940ERR_OK 成功，其它为序列生成失败
 */
static AD5940Err AppIMPSeqMeasureGen(void)
{
    AD5940Err error = AD5940ERR_OK;
    const uint32_t *pSeqCmd;
    uint32_t SeqLen;

    uint32_t WaitClks;
    SWMatrixCfg_Type sw_cfg;
    ClksCalInfo_Type clks_cal;

    clks_cal.DataType = DATATYPE_DFT;
    clks_cal.DftSrc = imp_cfg.DftSrc;
    clks_cal.DataCount = 1L<<(imp_cfg.DftNum+2); /* 2^(DFTNUMBER+2) */
    clks_cal.ADCSinc2Osr = imp_cfg.ADCSinc2Osr;
    clks_cal.ADCSinc3Osr = imp_cfg.ADCSinc3Osr;
    clks_cal.ADCAvgNum = imp_cfg.ADCAvgNum;
    clks_cal.RatioSys2AdcClk = imp_cfg.SysClkFreq/imp_cfg.AdcClkFreq;
    AD5940_ClksCalculate(&clks_cal, &WaitClks);

    AD5940_SEQGenCtrl(bTRUE);
    AD5940_SEQGpioCtrlS(AGPIO_Pin2); /* Set GPIO1, clear others that under control */
    AD5940_SEQGenInsert(SEQ_WAIT(16*250));  /* @todo wait 250us? */
    sw_cfg.Dswitch = SWD_RCAL0;
    sw_cfg.Pswitch = SWP_RCAL0;
    sw_cfg.Nswitch = SWN_RCAL1;
    sw_cfg.Tswitch = SWT_RCAL1|SWT_TRTIA;
    AD5940_SWMatrixCfgS(&sw_cfg);
	AD5940_AFECtrlS(AFECTRL_HSTIAPWR|AFECTRL_INAMPPWR|AFECTRL_EXTBUFPWR|\
                    AFECTRL_WG|AFECTRL_DACREFPWR|AFECTRL_HSDACPWR|\
                    AFECTRL_SINC2NOTCH, bTRUE);
    AD5940_AFECtrlS(AFECTRL_WG|AFECTRL_ADCPWR, bTRUE);  /* Enable Waveform generator */
    //delay for signal settling DFT_WAIT
    AD5940_SEQGenInsert(SEQ_WAIT(16*10));
    AD5940_AFECtrlS(AFECTRL_ADCCNV|AFECTRL_DFT, bTRUE);  /* Start ADC convert and DFT */
    AD5940_SEQGenInsert(SEQ_WAIT(WaitClks));
    //wait for first data ready
    AD5940_AFECtrlS(AFECTRL_ADCPWR|AFECTRL_ADCCNV|AFECTRL_DFT|AFECTRL_WG, bFALSE);  /* Stop ADC convert and DFT */

    /* Configure matrix for external Rz */
    sw_cfg.Dswitch = imp_cfg.DswitchSel;
    sw_cfg.Pswitch = imp_cfg.PswitchSel;
    sw_cfg.Nswitch = imp_cfg.NswitchSel;
    sw_cfg.Tswitch = SWT_TRTIA|imp_cfg.TswitchSel;
    AD5940_SWMatrixCfgS(&sw_cfg);
    AD5940_AFECtrlS(AFECTRL_ADCPWR|AFECTRL_WG, bTRUE);  /* Enable Waveform generator */
    AD5940_SEQGenInsert(SEQ_WAIT(16*10));  //delay for signal settling DFT_WAIT
    AD5940_AFECtrlS(AFECTRL_ADCCNV|AFECTRL_DFT, bTRUE);  /* Start ADC convert and DFT */
    AD5940_SEQGenInsert(SEQ_WAIT(WaitClks));  /* wait for first data ready */
    AD5940_AFECtrlS(AFECTRL_ADCCNV|AFECTRL_DFT|AFECTRL_WG|AFECTRL_ADCPWR, bFALSE);  /* Stop ADC convert and DFT */
    AD5940_AFECtrlS(AFECTRL_HSTIAPWR|AFECTRL_INAMPPWR|AFECTRL_EXTBUFPWR|\
                AFECTRL_WG|AFECTRL_DACREFPWR|AFECTRL_HSDACPWR|\
                AFECTRL_SINC2NOTCH, bFALSE);
    AD5940_SEQGpioCtrlS(0); /* Clr GPIO1 */

    AD5940_EnterSleepS();/* Goto hibernate */

    /* Sequence end. */
    error = AD5940_SEQGenFetchSeq(&pSeqCmd, &SeqLen);
    AD5940_SEQGenCtrl(bFALSE); /* Stop sequencer generator */

    if(error == AD5940ERR_OK)
    {
        imp_cfg.MeasureSeqInfo.SeqId = SEQID_0;
        imp_cfg.MeasureSeqInfo.SeqRamAddr = imp_cfg.InitSeqInfo.SeqRamAddr + imp_cfg.InitSeqInfo.SeqLen ;
        imp_cfg.MeasureSeqInfo.pSeqCmd = pSeqCmd;
        imp_cfg.MeasureSeqInfo.SeqLen = SeqLen;
        /* Write command to SRAM */
        AD5940_SEQCmdWrite(imp_cfg.MeasureSeqInfo.SeqRamAddr, pSeqCmd, SeqLen);
    }
    else
        return error; /* Error */

    return AD5940ERR_OK;
}

/**
 * @brief  校准 AD5940 ADC PGA 各档的失调与增益
 *        依次覆盖增益 1、1.5、2、4、9。
 * @param  None
 * @retval AD5940ERR_OK
 */
static AD5940Err AppADCPgaCal(void)
{
    ADCPGACal_Type pga_cal;

    /* Calibrate ADC PGA(offset and gain) */
    pga_cal.AdcClkFreq = imp_cfg.AdcClkFreq;
    pga_cal.SysClkFreq = imp_cfg.SysClkFreq;
    pga_cal.ADCPga = ADCPGA_1;
    pga_cal.ADCSinc2Osr = ADCSINC2OSR_1333;	/* 800kSPS/4/1333 = 150Hz,  T = 6.67ms*/
    pga_cal.ADCSinc3Osr = ADCSINC3OSR_4;
    pga_cal.TimeOut10us = 10*100;			/* 10ms max */
    pga_cal.VRef1p82 = 1.82f;
    pga_cal.VRef1p11  = 1.0979f;
    pga_cal.PGACalType = PGACALTYPE_OFFSETGAIN; /* Calibrate Offset and Gain errors */
    AD5940_ADCPGACal(&pga_cal);
    /* Calibrate Offset and Gain for PGA = 1.5 */
    pga_cal.ADCPga = ADCPGA_1P5;
    AD5940_ADCPGACal(&pga_cal);
    /* Calibrate Offset and Gain for PGA = 2 */
    pga_cal.ADCPga = ADCPGA_2;
    AD5940_ADCPGACal(&pga_cal);
    /* Calibrate Offset and Gain for PGA = 4 */
    pga_cal.ADCPga = ADCPGA_4;
    AD5940_ADCPGACal(&pga_cal);
    /* Calibrate Offset and Gain for PGA = 9 */
    pga_cal.ADCPga = ADCPGA_9;
    AD5940_ADCPGACal(&pga_cal);
    return AD5940ERR_OK;
}

/**
 * @brief  校准 AD5940 高速 DAC 的激励缓冲增益与 DAC 增益
 * @param  None
 * @retval AD5940ERR_OK
 */
static AD5940Err AppHSDACCal(void)
{
    HSDACCal_Type hsdac_cal;

    hsdac_cal.ExcitBufGain = EXCITBUFGAIN_2;	/**< Select from  EXCITBUFGAIN_2, EXCITBUFGAIN_0P25 */
    hsdac_cal.HsDacGain = HSDACGAIN_1; 				/**< Select from  HSDACGAIN_1, HSDACGAIN_0P2 */
    hsdac_cal.AfePwrMode = AFEPWR_LP;
    hsdac_cal.ADCSinc2Osr = ADCSINC2OSR_1333;
    hsdac_cal.ADCSinc3Osr = ADCSINC3OSR_4;
    AD5940_HSDACCal(&hsdac_cal);

    return AD5940ERR_OK;
}

//static AD5940Err AppRtiaCal(void)
//{
//   HSRTIACal_Type hsrtia_cal;
//   hsrtia_cal.AdcClkFreq = imp_cfg.AdcClkFreq;
//   hsrtia_cal.ADCSinc2Osr = imp_cfg.ADCSinc2Osr;
//   hsrtia_cal.ADCSinc3Osr = imp_cfg.ADCSinc3Osr;
//   hsrtia_cal.bPolarResult = bTRUE; /* We need magnitude and phase here */
//   hsrtia_cal.DftCfg.DftNum = imp_cfg.DftNum;
//   hsrtia_cal.DftCfg.DftSrc = imp_cfg.DftSrc;
//   hsrtia_cal.DftCfg.HanWinEn = imp_cfg.HanWinEn;
//   hsrtia_cal.fRcal= imp_cfg.RcalVal;
//   hsrtia_cal.HsTiaCfg.DiodeClose = bFALSE;
//   hsrtia_cal.HsTiaCfg.HstiaBias = HSTIABIAS_1P1;
//   hsrtia_cal.HsTiaCfg.HstiaCtia = imp_cfg.CtiaSel;
//   hsrtia_cal.HsTiaCfg.HstiaDeRload = HSTIADERLOAD_OPEN;
//   hsrtia_cal.HsTiaCfg.HstiaDeRtia = HSTIADERTIA_TODE;
//   hsrtia_cal.HsTiaCfg.HstiaRtiaSel = imp_cfg.HstiaRtiaSel;
//   hsrtia_cal.SysClkFreq = imp_cfg.SysClkFreq;
//   if(imp_cfg.SweepCfg.SweepEn == bTRUE)
//   {
//      uint32_t i;
//      imp_cfg.SweepCfg.SweepIndex = 0;  /* Reset index */
//      for(i=0;i<imp_cfg.SweepCfg.SweepPoints;i++)
//      {
//         AD5940_SweepNext(&imp_cfg.SweepCfg, &hsrtia_cal.fFreq);
//         AD5940_HSRtiaCal(&hsrtia_cal, imp_cfg.RtiaCalTable[i]);
//         printf("Freq:%.2f,Mag:%.2f,Phase:%fDegree\n", hsrtia_cal.fFreq, imp_cfg.RtiaCalTable[i][0],
//         imp_cfg.RtiaCalTable[i][1]*180/MATH_PI);
//       }
//       imp_cfg.RtiaCurrValue[imp_cfg.SweepCfg.SweepIndex] = imp_cfg.RtiaCalTable[i][0];
//       imp_cfg.RtiaCurrValue[imp_cfg.SweepCfg.SweepIndex] = imp_cfg.RtiaCalTable[i][0];
//       imp_cfg.SweepCfg.SweepIndex = 0;  /* Reset index */
//   }
//   else
//   {
//      hsrtia_cal.fFreq = imp_cfg.SinFreq;
//      AD5940_HSRtiaCal(&hsrtia_cal, imp_cfg.RtiaCurrValue);
//      printf("RtiaMag:%.2f,Phase:%fDegree\n", imp_cfg.RtiaCurrValue[0],
//      imp_cfg.RtiaCurrValue[1]*180/MATH_PI);
//   }
//   return AD5940ERR_OK;
//}

/* Modify registers when AFE wakeup */
/**
 * @brief  AFE 唤醒后按采集计数或同步停止请求关闭唤醒定时器
 *        NumOfData 为正时，采满指定组数即停；StopRequired 为真时也立即停。
 * @param  pData FIFO 数据，本函数不改写内容
 * @param  pDataCount 本次读到的字数
 * @retval AD5940ERR_OK
 */
int32_t AppIMPRegModify(int32_t * const pData, uint32_t *pDataCount)
{
    if(imp_cfg.NumOfData > 0)
    {
        imp_cfg.FifoDataCount += *pDataCount/4;
        if(imp_cfg.FifoDataCount >= imp_cfg.NumOfData)
        {
            AD5940_WUPTCtrl(bFALSE);
            return AD5940ERR_OK;
        }
    }
    if(imp_cfg.StopRequired == bTRUE)
    {
        AD5940_WUPTCtrl(bFALSE);
        return AD5940ERR_OK;
    }
    return AD5940ERR_OK;
}

/**
 * @brief  从笛卡尔坐标（实部/虚部）计算极坐标（幅度/相位）
 * @param  pCart DFT 直角坐标结果
 * @param  pMag 输出幅值
 * @param  pPhase 输出相位，单位弧度；虚部取反以匹配 AD5940 约定
 * @retval None
 */
static void calc_polar_from_cartesian(const iImpCar_Type *pCart, float *pMag, float *pPhase)
{
    float real = (float)pCart->Real;
    float imag = (float)pCart->Image;
    *pMag = sqrtf(real * real + imag * imag);
    *pPhase = atan2f(-imag, real);
}

/**
 * @brief  PolarToComplex
 * @param  z
 * @retval 返回值
 */
// 将极坐标转换为直角坐标
Complex_t PolarToComplex(PolarImpedance_t z)
{
    Complex_t c;
    float phase_rad = z.phase_deg * MATH_PI / 180.0f;
    c.real = z.mag * cosf(phase_rad); // 使用 cosf，利用硬件 FPU
    c.imag = z.mag * sinf(phase_rad); // 使用 sinf，利用硬件 FPU
    return c;
}

/**
 * @brief  Complex_Sub
 * @param  a
 * @param  b
 * @retval 返回值
 */
// 复数减法: A - B
Complex_t Complex_Sub(Complex_t a, Complex_t b) {
    Complex_t res;
    res.real = a.real - b.real;
    res.imag = a.imag - b.imag;
    return res;
}

/**
 * @brief  Complex_Mul
 * @param  a
 * @param  b
 * @retval 返回值
 */
// 复数乘法: A * B
Complex_t Complex_Mul(Complex_t a, Complex_t b) {
    Complex_t res;
    res.real = a.real * b.real - a.imag * b.imag;
    res.imag = a.real * b.imag + a.imag * b.real;
    return res;
}

/**
 * @brief  Complex_Div
 * @param  a
 * @param  b
 * @retval 返回值
 */
// 复数除法: A / B
Complex_t Complex_Div(Complex_t a, Complex_t b) {
    Complex_t res;
    float den = b.real * b.real + b.imag * b.imag; // 分母

    // 增加防除零保护
    if (den < 1e-6f) {
        res.real = 0.0f;
        res.imag = 0.0f;
        return res;
    }

    res.real = (a.real * b.real + a.imag * b.imag) / den;
    res.imag = (a.imag * b.real - a.real * b.imag) / den;
    return res;
}

// 复数求模 (cabs)
float Complex_Mag(Complex_t c) {
    return sqrtf(c.real * c.real + c.imag * c.imag);
}

/**
 * @brief  全功能 OSL 阻抗标定解算核心
 * @param  meas
 * @param  short_cal
 * @param  open_cal
 * @retval 返回包含 R、X、Mag、Phase 的完整结构体
 */
CalResult_t Calibrate_Impedance_OSL(PolarImpedance_t meas, PolarImpedance_t short_cal, PolarImpedance_t open_cal) {
    Complex_t Z_m = PolarToComplex(meas);
    Complex_t Z_s = PolarToComplex(short_cal);
    Complex_t Z_o = PolarToComplex(open_cal);

    // OSL 核心公式计算
    Complex_t Z_diff = Complex_Sub(Z_m, Z_s);
    Complex_t Z_op   = Complex_Sub(Z_o, Z_s);
    Complex_t Denominator = Complex_Sub(Z_op, Z_diff);
    Complex_t Numerator = Complex_Mul(Z_diff, Z_op);

    // 得到解算后的真实复阻抗
    Complex_t Z_actual = Complex_Div(Numerator, Denominator);

    // 组装最终的校准输出报表
    CalResult_t result;
    result.R = Z_actual.real; // 剥离出的纯电阻
    result.X = Z_actual.imag; // 剥离出的纯电抗 (正代表电感感抗，负代表电容容抗)

    // 反向转换为极坐标，供显示或后续计算
    result.mag = sqrtf(Z_actual.real * Z_actual.real + Z_actual.imag * Z_actual.imag);
    result.phase_deg = atan2f(Z_actual.imag, Z_actual.real) * 180.0f / MATH_PI;

    return result;
}

/* 四舍五入到 0.1 Ω */
/**
 * @brief  loop_filt_quantize
 * @param  ohms
 * @retval 返回值
 */
static float loop_filt_quantize(float ohms)
{
    return roundf(ohms * 10.0f) * LOOP_FILT_STEP_OHM;
}

/**
 * @brief  把最新校正幅值写入该通道最近 4 点环形缓冲
 * @param  p_f 该通道滤波状态
 * @param  raw_mag 校正后的阻抗幅值，单位 Ω
 * @retval None
 */
static void loop_filt_push(loop_ui_filter_t *p_f, float raw_mag)
{
    p_f->recent[p_f->recent_i] = raw_mag;
    p_f->recent_i++;
    if (p_f->recent_i >= (uint8_t)LOOP_FILT_TRACK_N) {
        p_f->recent_i = 0U;
    }
    if (p_f->recent_n < (uint8_t)LOOP_FILT_TRACK_N) {
        p_f->recent_n++;
    }
}

/* 4 点排序网络，返回中间两点的均值。输入顺序无关 */
/**
 * @brief  loop_filt_median4
 * @param  s
 * @retval 返回值
 */
static float loop_filt_median4(const float *s)
{
    float a = s[0];
    float b = s[1];
    float c = s[2];
    float d = s[3];
    float t;

    if (a > b) { t = a; a = b; b = t; }
    if (c > d) { t = c; c = d; d = t; }
    if (a > c) { t = a; a = c; c = t; }
    if (b > d) { t = b; b = d; d = t; }
    if (b > c) { t = b; b = c; c = t; }
    return 0.5f * (b + c);
}

/**
 * @brief  清除显示确认计数，使后续偏离重新累计
 * @param  p_f 该通道滤波状态
 * @retval None
 */
static void loop_filt_clear_run(loop_ui_filter_t *p_f)
{
    p_f->side = 0;
    p_f->run = 0U;
}

/* 最近 4 点构成新的窄簇且整簇离开当前显示，则用簇均值重钉 */
/**
 * @brief  loop_filt_try_track
 * @param  p_f
 * @retval 返回值
 */
static uint8_t loop_filt_try_track(loop_ui_filter_t *p_f)
{
    float med;
    float sum;
    float dev;
    uint8_t i;

    if (p_f->recent_n < (uint8_t)LOOP_FILT_TRACK_N) {
        return 0U;
    }
    med = loop_filt_median4(p_f->recent);
    if (fabsf(med - p_f->ui_val) < LOOP_FILT_TRACK_OHM) {
        return 0U;
    }
    sum = 0.0f;
    for (i = 0U; i < (uint8_t)LOOP_FILT_TRACK_N; i++) {
        dev = fabsf(p_f->recent[i] - med);
        if (dev > LOOP_FILT_TRACK_DEV) {
            return 0U;
        }
        sum += p_f->recent[i];
    }
    p_f->est = sum / (float)LOOP_FILT_TRACK_N;
    p_f->ui_val = loop_filt_quantize(p_f->est);
    loop_filt_clear_run(p_f);
    return 1U;
}

/* 估计值在显示的同一侧持续偏离，才跟随零点几欧的变化 */
/**
 * @brief  loop_filt_confirm
 * @param  p_f
 * @retval None
 */
static void loop_filt_confirm(loop_ui_filter_t *p_f)
{
    int8_t side;

    if (p_f->est > (p_f->ui_val + LOOP_FILT_CONFIRM_OHM)) {
        side = 1;
    } else if (p_f->est < (p_f->ui_val - LOOP_FILT_CONFIRM_OHM)) {
        side = -1;
    } else {
        side = 0;
    }

    if (side == 0) {
        loop_filt_clear_run(p_f);
        return;
    }
    if (side != p_f->side) {
        p_f->side = side;
        p_f->run = 0U;
    }
    if (p_f->run < 0xFFU) {
        p_f->run++;
    }
    if (p_f->run >= (uint8_t)LOOP_FILT_CONFIRM_N) {
        p_f->ui_val = loop_filt_quantize(p_f->est);
        loop_filt_clear_run(p_f);
    }
}

/**
 * @brief  单通道上报滤波
 * @param  p_f 该通道的滤波状态，全零表示尚未采样
 * @param  raw_mag 校正后的阻抗幅值，已按上报量程饱和 (Ω)
 * @retval 上传给上位机的幅值，分辨率 0.1 Ω
 */
static float loop_ui_filter_apply(loop_ui_filter_t *p_f, float raw_mag)
{
    loop_filt_push(p_f, raw_mag);

    if (p_f->seed_n < (uint8_t)LOOP_FILT_SEED_N) {
        p_f->seed_sum += raw_mag;
        p_f->seed_n++;
        p_f->est = p_f->seed_sum / (float)p_f->seed_n;
        if ((p_f->seed_n == 1U) ||
            (fabsf(p_f->est - p_f->ui_val) >= LOOP_FILT_HOLD_OHM)) {
            p_f->ui_val = loop_filt_quantize(p_f->est);
        }
        return p_f->ui_val;
    }

    if (loop_filt_try_track(p_f) != 0U) {
        return p_f->ui_val;
    }

    /* 孤立大数（例如开路钳位）不拉估计值；成簇后由快跟处理 */
    if (fabsf(raw_mag - p_f->est) <= LOOP_FILT_GATE_OHM) {
        p_f->est += LOOP_FILT_ALPHA * (raw_mag - p_f->est);
    }
    if (fabsf(p_f->est - p_f->ui_val) >= LOOP_FILT_HOLD_OHM) {
        p_f->ui_val = loop_filt_quantize(p_f->est);
        loop_filt_clear_run(p_f);
        return p_f->ui_val;
    }
    loop_filt_confirm(p_f);
    return p_f->ui_val;
}

/**
 * @brief  处理 AD5940 FIFO 中的 DFT 结果
 *        校准采集中只累加原始极坐标，满 20 点后写入短路或开路系数。
 *        正常测量时用 RCAL 换算幅值/相位，再经短路/开路标定得到幅值；
 *        超过上报上限则钳位，经通道滤波后写入并联值或当前杆对通道。
 *        杆对循环放电测量时，本笔处理完立即切到下一对。
 * @param  pData 输入为 DFT 原始字，输出被复用为幅值/相位
 * @param  pDataCount 输入为字数，输出为阻抗结果组数；校准分支输出 0
 * @retval 0
 */
int32_t loop_imp_data_process(int32_t * const pData, uint32_t *pDataCount)
{
    uint32_t DataCount = *pDataCount;
    uint32_t ImpResCount = DataCount / 4;
    uint8_t  ch;
    fImpPol_Type * const pOut = (fImpPol_Type*)pData;
    iImpCar_Type * pSrcData = (iImpCar_Type*)pData;

    *pDataCount = 0;
    DataCount = (DataCount / 4) * 4;

    /* Convert DFT result to int32_t type */
    convert_to_int32(pData, DataCount);

    /* ---- 校准采集分支：累加原始极坐标，不进入 OSL 解算 ---- */
    if (g_cal_ctx.state == LOOP_CAL_STATE_RUNNING)
    {
        iImpCar_Type *pSrc = (iImpCar_Type*)pData;
        for (uint32_t i = 0U; i < ImpResCount; i++)
        {
            if (g_cal_ctx.sample_count < (uint32_t)LOOP_CAL_SAMPLE_TARGET)
            {
                iImpCar_Type *pDftRcal = pSrc++;
                iImpCar_Type *pDftRz   = pSrc++;
                float RcalMag, RcalPhase;
                float RzMag, RzPhase;

                calc_polar_from_cartesian(pDftRcal, &RcalMag, &RcalPhase);
                calc_polar_from_cartesian(pDftRz,   &RzMag,   &RzPhase);

                float cal_mag   = (RcalMag / RzMag * imp_cfg.RcalVal);
                float cal_phase = (RcalPhase - RzPhase);

                g_cal_ctx.mag_sum   += cal_mag;
                g_cal_ctx.phase_sum += cal_phase;
                g_cal_ctx.sample_count++;
            }
            else
            {
                /* 已采满，跳过多余数据 */
                pSrc++;
                pSrc++;
            }
        }

        if (g_cal_ctx.sample_count >= (uint32_t)LOOP_CAL_SAMPLE_TARGET)
        {
            float avg_mag       = g_cal_ctx.mag_sum   / (float)LOOP_CAL_SAMPLE_TARGET;
            float avg_phase_deg = (g_cal_ctx.phase_sum / (float)LOOP_CAL_SAMPLE_TARGET)
                                  * 180.0f / (float)MATH_PI;
            if (g_cal_ctx.cal_type == 0U)
            {
                cal_short.mag       = avg_mag;
                cal_short.phase_deg = avg_phase_deg;
                g_cal_short_valid   = IMP_CAL_VALID_FLAG;
            }
            else
            {
                cal_open.mag        = avg_mag;
                cal_open.phase_deg  = avg_phase_deg;
                g_cal_open_valid    = IMP_CAL_VALID_FLAG;
            }
            g_cal_ctx.state = LOOP_CAL_STATE_DONE;
            LOG_I("Loop cal done: type=%u mag=%.4f phase=%.4f deg",
                  (unsigned)g_cal_ctx.cal_type, avg_mag, avg_phase_deg);
        }
        *pDataCount = 0U;
        return 0;
    }

    for(uint32_t i = 0; i < ImpResCount; i++)
    {
        iImpCar_Type *pDftRcal = pSrcData++;
        iImpCar_Type *pDftRz = pSrcData++;
        float RcalMag, RcalPhase;
        float RzMag, RzPhase;
        float imp_ohm;

        calc_polar_from_cartesian(pDftRcal, &RcalMag, &RcalPhase);
        calc_polar_from_cartesian(pDftRz, &RzMag, &RzPhase);

        pOut[i].Magnitude = RcalMag / RzMag * imp_cfg.RcalVal;
        pOut[i].Phase = RcalPhase - RzPhase;
        LOG_D("AD5940 RzMag: %f Ohm, RzPhase: %f deg",
              pOut[i].Magnitude, pOut[i].Phase * 180.0f / (float)MATH_PI);
        PolarImpedance_t meas;
        meas.mag = pOut[i].Magnitude;
        meas.phase_deg = pOut[i].Phase*180/MATH_PI;
        CalResult_t res_L = Calibrate_Impedance_OSL(meas, cal_short, cal_open);
        LOG_D("Cal R=%.2f, X=%.2f, mag=%.2f, phase=%.2f",
              res_L.R, res_L.X, res_L.mag, res_L.phase_deg);
        
        imp_ohm = res_L.mag;
        if (imp_ohm > LOOP_IMP_UPLOAD_LIMIT) {
            imp_ohm = LOOP_IMP_UPLOAD_LIMIT;
        }
        /* 按对扫掠时写入当前杆对的通道，否则写并联值通道 */
        ch = (g_pair_cycle_active != 0U) ? g_pair_idx : (uint8_t)LOOP_IMP_LUMPED_IDX;
        g_imp_bank[ch] = loop_ui_filter_apply(&g_ui_filter[ch], imp_ohm);
    }

    /* 按对扫掠：本笔测量属于当前杆对，处理完立即切到下一对。
       切换落在序列结束后的空闲窗口里，外部通路有 RCAL 窗口兜底稳定时间。 */
    if (g_pair_cycle_active != 0U) {
        loop_pair_advance();
    }

    *pDataCount = ImpResCount;
    return 0;
}

/**
 * @brief  AD5940 FIFO 阈值中断处理
 *        唤醒 AFE 后读取 FIFO，必要时按采集计数停测，再交给数据处理。
 * @param  pBuff 读 FIFO 与处理结果共用的缓冲
 * @param  pCount 输入为缓冲容量，输出为阻抗结果组数
 * @retval 0 成功；唤醒失败返回 AD5940ERR_WAKEUP
 */
int32_t loop_imp_isr(void *pBuff, uint32_t *pCount)
{
    uint32_t BuffCount;
    uint32_t FifoCnt;
    BuffCount = *pCount;

    *pCount = 0;

    if(AD5940_WakeUp(10) > 10)          /* Wakeup AFE by read register, read 10 times at most */
        return AD5940ERR_WAKEUP;        /* Wakeup Failed */
    AD5940_SleepKeyCtrlS(SLPKEY_LOCK);  /* Prohibit AFE to enter sleep mode. */

    if(AD5940_INTCTestFlag(AFEINTC_0, AFEINTSRC_DATAFIFOTHRESH) == bTRUE)
    {
        /* Now there should be 4 data in FIFO */
        FifoCnt = (AD5940_FIFOGetCnt() / 4) * 4;

        if(FifoCnt > BuffCount)
        {
            ///@todo buffer is limited.
        }
        AD5940_FIFORd((uint32_t *)pBuff, FifoCnt);
        AD5940_INTCClrFlag(AFEINTSRC_DATAFIFOTHRESH);
        AppIMPRegModify(pBuff, &FifoCnt);   /* If there is need to do AFE re-configure, do it here when AFE is in active state */
        AD5940_SleepKeyCtrlS(SLPKEY_UNLOCK);  /* Allow AFE to enter sleep mode. */
        /* Process data */
        loop_imp_data_process((int32_t*)pBuff,&FifoCnt);
        *pCount = FifoCnt;
        return 0;
    }

    return 0;
}

/**
 * @brief  回路阻抗后台任务
 *        仅在回路测量工作模式下响应 AD5940 中断标志；
 *        ISR 唤醒失败时锁存回路阻抗测量芯片故障。
 * @param  None
 * @retval None
 */
void loop_imp_task(void)
{
    uint32_t temp = 0U;

    if (port_ctrl_get_mode() == PORT_MODE_LOOP_IMP) {

        if(AD5940_GetMCUIntFlag()) {
            AD5940_ClrMCUIntFlag();
            temp = APPBUFF_SIZE;
            if (loop_imp_isr(AppBuff, &temp) != 0) {
                temp = 0U;
                fault_set(FAULT_CODE_AD5940);
            }
        }
    }
}

/**
 * @brief  探测 AD5940 芯片 ID 是否合法
 * @param  None
 * @retval 0 芯片在位，-1 未识别
 */
int32_t loop_imp_probe(void)
{
    uint32_t id;

    id = AD5940_GetChipID();
    if ((id == 0x5500U) || (id == 0x5501U) || (id == 0x5502U)) {
        return 0;
    }
    return -1;
}

/**
 * @brief  把回路阻抗钳位到上报量程
 *        大于上限或小于 0 时改为上限，避免开路或负值直接上报。
 * @param  imp 待钳位的阻抗，单位 Ω
 * @retval 钳位后的阻抗
 */
static float loop_imp_clamp(float imp)
{
    if ((imp > LOOP_IMP_UPLOAD_LIMIT) || (imp < 0.0f)) {
        imp = LOOP_IMP_UPLOAD_LIMIT;
    }
    return imp;
}

/**
 * @brief  读取并联口径的最新回路阻抗
 *        杆对循环放电失能时使用该单值；读出前再做一次上报钳位。
 * @param  None
 * @retval 钳位后的阻抗幅值，单位 Ω
 */
float loop_imp_get_data(void)
{
    return loop_imp_clamp(g_imp_bank[LOOP_IMP_LUMPED_IDX]);
}

/**
 * @brief  进入回路测量并启动采集
 *        按对扫掠使能时先把位图收窄到第一对并复位轮次；否则恢复预设位图按单值口径采集。
 * @param  None
 * @retval 0 成功
 * @retval 负值 启动失败
 */
int32_t loop_imp_begin_measure(void)
{
    (void)memset(g_ui_filter, 0, sizeof(g_ui_filter));
    (void)memset(g_imp_bank, 0, sizeof(g_imp_bank));
    g_round_done    = 0U;
    g_round_seq     = 0U;
    g_pair_measured = 0U;
    g_pair_idx      = 0U;

    if ((port_ctrl_pair_cycle_is_enabled() != 0U) &&
        (!port_ctrl_is_imp_cal_session_active())) {
        g_pair_cycle_active = 1U;
        if (port_ctrl_pair_cycle_apply_pair(0U) != 0) {
            LOG_E("Pair sweep: apply pair 0 bitmap failed");
            g_pair_cycle_active = 0U;
            return -1;
        }
    } else {
        /* 校准会话内一律单值口径，并恢复合法全通位图 */
        g_pair_cycle_active = 0U;
        (void)port_ctrl_pair_cycle_restore();
    }

    return loop_imp_ctrl(IMPCTRL_START, NULL);
}

/**
 * @brief  本次回路测量是否按杆对循环采集杆对回路阻抗
 * @param  None
 * @retval 1=按对扫掠，0=单值并联口径
 */
uint8_t loop_imp_pair_cycle_is_active(void)
{
    return g_pair_cycle_active;
}

/**
 * @brief  是否已完成至少一个完整杆对轮次
 *        作为 0x36/0x37 上报的就绪门槛。
 * @param  None
 * @retval 1=已完成至少一轮，0=尚未完成
 */
uint8_t loop_imp_round_ready(void)
{
    return g_round_done;
}

/**
 * @brief  已完成的杆对轮次计数
 *        供 0x37 判断是否出现新一轮。
 * @param  None
 * @retval 完成轮次
 */
uint32_t loop_imp_round_seq(void)
{
    return g_round_seq;
}

/**
 * @brief  拷贝各杆对的杆对回路阻抗
 *        每个值读出前按上报量程钳位。
 * @param  p_out 输出缓冲区
 * @param  max_count 缓冲区最多容纳的 float 数
 * @retval 实际写入的数量，不超过杆对数；p_out 为空时返回 0
 */
uint8_t loop_imp_copy_pair_data(float *p_out, uint8_t max_count)
{
    uint8_t i;
    uint8_t n;

    if (p_out == NULL) {
        return 0U;
    }
    n = (max_count < (uint8_t)PORT_PAIR_COUNT) ? max_count : (uint8_t)PORT_PAIR_COUNT;

    for (i = 0U; i < n; i++) {
        p_out[i] = loop_imp_clamp(g_imp_bank[i]);
    }
    return n;
}

/**
 * @brief  启动回路阻抗校准（短路/开路）
 *        须已在 0x38 回路校准会话内。切换到回路校准硬件覆盖
 *        （继电器+POL_A 极性+电极位图 0x1FFFFFE），覆盖保持到会话退出。
 * @param  cal_value 校准阻值：0x0000=短路，0xFFFF=开路，其余值非法
 * @retval 0 成功启动
 * @retval -1 校准进行中（忙）
 * @retval -2 校准阻值非法
 * @retval -4 阻抗模块未初始化
 * @retval -5 校准硬件状态切换失败
 * @retval -6 未进入校准会话
 */
int32_t loop_imp_start_calibration(uint16_t cal_value)
{
    int32_t pc_ret;

    if (g_cal_ctx.state == LOOP_CAL_STATE_RUNNING) {
        return -1;                      /* BUSY */
    }
    if (!port_ctrl_is_imp_cal_session_active()) {
        return -6;                      /* 未进入校准会话 */
    }
    if (cal_value == 0x0000U) {
        g_cal_ctx.cal_type = 0U;
    } else if (cal_value == 0xFFFFU) {
        g_cal_ctx.cal_type = 1U;
    } else {
        return -2;                      /* INVALID_PARAM */
    }
    if (imp_cfg.IMPInited == bFALSE) {
        return -4;
    }

    /* 备份校准前测量是否在运行：收尾时仅当原在运行才恢复持续采集，
       避免校准前未测量时被意外启动而持续打印 R= */
    g_cal_ctx.measuring_before = g_loop_measuring;

    /* 切到回路校准硬件覆盖（已在覆盖中则保持，不改会话快照） */
    pc_ret = port_ctrl_enter_loop_calibration();
    if (pc_ret != 0) {
        LOG_E("port_ctrl_enter_loop_calibration failed: %d", pc_ret);
        return -5;                      /* 硬件切换失败 */
    }

    g_cal_ctx.sample_count = 0U;
    g_cal_ctx.mag_sum      = 0.0f;
    g_cal_ctx.phase_sum    = 0.0f;
    g_cal_ctx.state        = LOOP_CAL_STATE_RUNNING;

    /* 利用现有 NumOfData 机制：采满 10 个自动停 WUPT */
    imp_cfg.NumOfData      = (int32_t)LOOP_CAL_SAMPLE_TARGET;
    imp_cfg.FifoDataCount  = 0U;
    imp_cfg.StopRequired   = bFALSE;

    LOG_I("Loop cal start: type=%u (cal_value=0x%04X)",
          (unsigned)g_cal_ctx.cal_type, cal_value);

    return loop_imp_ctrl(IMPCTRL_START, NULL);
}

/**
 * @brief  获取校准状态
 * @param  None
 * @retval 返回值
 */
uint8_t loop_imp_get_calibration_state(void)
{
    return g_cal_ctx.state;
}

/**
 * @brief  清除校准状态（上层读取 DONE/ERROR 后调用，恢复 IDLE）
 * @param  None
 * @retval None
 */
void loop_imp_clear_calibration_state(void)
{
    g_cal_ctx.state = LOOP_CAL_STATE_IDLE;
}

/**
 * @brief  回路测量是否正在运行
 * @param  None
 * @retval 1=运行中，0=已停止
 */
uint8_t loop_imp_is_measuring(void)
{
    return g_loop_measuring;
}

/**
 * @brief  短路与开路校准系数是否均已有效
 * @param  None
 * @retval 1=两者均有效，0=尚未齐备
 */
uint8_t loop_imp_is_pair_calibrated(void)
{
    uint8_t calibrated = 0U;

    if ((g_cal_short_valid == IMP_CAL_VALID_FLAG) &&
        (g_cal_open_valid == IMP_CAL_VALID_FLAG)) {
        calibrated = 1U;
    }
    return calibrated;
}

/**
 * @brief  中止正在进行的回路校准（超时等场景）
 * @param  None
 * @retval None
 */
void loop_imp_abort_calibration(void)
{
    if (g_cal_ctx.state != LOOP_CAL_STATE_RUNNING) {
        return;
    }

    LOG_W("Loop cal aborted");
    (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
    imp_cfg.NumOfData = -1;
    g_cal_ctx.state = LOOP_CAL_STATE_IDLE;
}

/**
 * @brief  校准收尾：结束本次采集，保持校准硬件覆盖直到 0x38 退出
 * @param  None
 * @retval None
 */
static void loop_imp_calibration_finalize(void)
{
    imp_cfg.NumOfData = -1;
    (void)loop_imp_ctrl(IMPCTRL_STOPNOW, NULL);
}

/**
 * @brief  校准后台任务（主循环周期调用）
 *        在 DONE 时持久化校准系数到 Flash；ERROR 时不改硬件。
 *        硬件覆盖保持到校准会话退出。
 * @param  None
 * @retval None
 */
void loop_imp_calibration_task(void)
{
    if (g_cal_ctx.state == LOOP_CAL_STATE_DONE) {
        /* 仅当短路、开路均已校准才持久化到 Flash；只完成一方则结果暂存 RAM，
           待另一方完成后再一并写入。测量已由 NumOfData 机制自动停止。 */
        if ((g_cal_short_valid == IMP_CAL_VALID_FLAG) &&
            (g_cal_open_valid  == IMP_CAL_VALID_FLAG)) {
            int ret = imp_cal_save();
            if (ret != 0) {
                LOG_E("Imp cal persist failed: %d", ret);
                g_cal_ctx.state = LOOP_CAL_STATE_ERROR;
            }
        } else {
            LOG_I("Imp cal done but pair incomplete (short=%u open=%u), defer persist",
                  (unsigned)g_cal_short_valid, (unsigned)g_cal_open_valid);
        }
        loop_imp_calibration_finalize();
    } else if (g_cal_ctx.state == LOOP_CAL_STATE_ERROR) {
        loop_imp_calibration_finalize();
    }
}

/* Private functions ---------------------------------------------------------*/
/**
 * @brief  按对扫掠推进：本轮最后一对测完后置轮次完成，回到第一对开始下一轮
 * @param  None
 * @retval None
 */
static void loop_pair_advance(void)
{
    g_pair_measured++;

    if (g_pair_idx >= (uint8_t)(PORT_PAIR_COUNT - 1U)) {
        if (g_pair_measured >= (uint8_t)PORT_PAIR_COUNT) {
            g_round_done = 1U;
            g_round_seq++;
        }
        g_pair_idx      = 0U;
        g_pair_measured = 0U;
    } else {
        g_pair_idx++;
    }

    (void)port_ctrl_pair_cycle_apply_pair(g_pair_idx);
}

/**
 * @brief  把 AD5940 DFT 结果从 18 位补码扩展为 int32_t
 *        先保留低 18 位；bit17 为符号位时把高位填 1。
 * @param  pData DFT 原始缓冲，原地改写
 * @param  DataCount 字数
 * @retval None
 */
static void convert_to_int32(int32_t *pData, uint32_t DataCount)
{
    for(uint32_t i = 0; i < DataCount; i++)
    {
        pData[i] &= 0x3ffff;        /* 提取低18位 */
        if( pData[i] & (1L << 17) ) /* Bit17是符号位 */
        {
            pData[i] |= 0xfffc0000; /* 18位补码，bit17是符号位 */
        }
    }
}

/**
 * @brief  从 Flash 加载阻抗校准系数
 * @param  None
 * @retval 0 成功
 * @retval -1 失败（魔术码/CRC 不匹配或读失败，沿用编译期默认值）
 */
static int imp_cal_load(void)
{
    imp_cal_data_t buf;
    size_t retlen = 0U;
    int ret;

    ret = mtd_read(&bsp_flash_info, (mtd_addr_t)IMP_CAL_DATA_BASE_ADDR,
                   sizeof(buf), &retlen, (uint8_t*)&buf);
    if ((ret != 0) || (retlen != sizeof(buf)) ||
        (buf.magic != (uint64_t)IMP_CAL_DATA_MAGIC_NUM)) {
        g_cal_short_valid = 0x00U;
        g_cal_open_valid  = 0x00U;
        LOG_W("Imp cal data invalid, keep compiled defaults");
        return -1;
    }

    if ((uint16_t)crc16_modbus((const uint8_t*)&buf,
                               offsetof(imp_cal_data_t, crc)) != buf.crc) {
        g_cal_short_valid = 0x00U;
        g_cal_open_valid  = 0x00U;
        LOG_E("Imp cal CRC mismatch, keep compiled defaults");
        return -1;
    }

    cal_short          = buf.cal_short;
    cal_open           = buf.cal_open;
    g_cal_short_valid  = buf.short_valid;
    g_cal_open_valid   = buf.open_valid;
    LOG_I("Imp cal loaded: short[v=%u] open[v=%u] short=%.4f@%.4f open=%.4f@%.4f",
          (unsigned)g_cal_short_valid, (unsigned)g_cal_open_valid,
          cal_short.mag, cal_short.phase_deg,
          cal_open.mag,  cal_open.phase_deg);
    return 0;
}

/**
 * @brief  保存阻抗校准系数到 Flash（擦除-写入）
 * @param  None
 * @retval 0 成功
 * @retval -1 失败
 */
static int imp_cal_save(void)
{
    imp_cal_data_t buf;
    struct erase_info info;
    size_t retlen = 0U;
    int ret;

    buf.magic       = (uint64_t)IMP_CAL_DATA_MAGIC_NUM;
    buf.short_valid = g_cal_short_valid;
    buf.open_valid  = g_cal_open_valid;
    buf.cal_short   = cal_short;
    buf.cal_open    = cal_open;
    buf.crc         = (uint16_t)crc16_modbus((const uint8_t*)&buf,
                                           offsetof(imp_cal_data_t, crc));
    (void)memset(buf.reserved, 0xFFU, sizeof(buf.reserved));

    info.addr = (mtd_addr_t)IMP_CAL_DATA_BASE_ADDR;
    info.len  = (mtd_addr_t)sizeof(buf);
    ret = mtd_erase(&bsp_flash_info, &info);
    if (ret != 0) {
        return ret;
    }

    ret = mtd_write(&bsp_flash_info, (mtd_addr_t)IMP_CAL_DATA_BASE_ADDR,
                    sizeof(buf), &retlen, (const uint8_t*)&buf);
    if ((ret != 0) || (retlen != sizeof(buf))) {
        return -1;
    }

    LOG_I("Imp cal saved to flash: short=%.4f@%.4f open=%.4f@%.4f",
          cal_short.mag, cal_short.phase_deg,
          cal_open.mag,  cal_open.phase_deg);
    return 0;
}
