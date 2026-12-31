/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : board.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-12-16
 * @brief     : 板级初始化：时钟、调试口与片上外设
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.完成时钟、RTT 日志与 BSP 外设初始化
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "board.h"

#include "SEGGER_RTT.h"
#include "log.h"

#include "bsp_gpio.h"
#include "bsp_dwt.h"
#include "bsp_usart.h"
#include "bsp_spi.h"
#include "bsp_i2c.h"
#include "bsp_iwdg.h"
#include "bsp_tim.h"
#include "bsp_adc.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/
static void SystemClock_Config(void);
static void rtt_output_handler(const char *msg, size_t len);

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  初始化 HAL、系统时钟、调试日志与板级外设
 * @param  None
 * @retval None
 */
void board_init(void)
{ 
    /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
    HAL_Init();

    /* Configure the system clock */
    SystemClock_Config();
    
    HAL_Delay(1000);
    
    /* 调试初始化 */
    SEGGER_RTT_Init();
    SEGGER_RTT_ConfigUpBuffer(0, "RTTUP", NULL, 0, SEGGER_RTT_MODE_NO_BLOCK_SKIP);
    log_init();
    log_register_handler("rtt", rtt_output_handler);
    log_enable_handler("rtt");
    
    LOG_I("SYSCLK frequency is %dHz!", HAL_RCC_GetSysClockFreq());
    
    __HAL_DBGMCU_FREEZE_IWDG();

    /* 检查复位源 */
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST)) {
        LOG_I("Software reset.");
    }
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)) {
        LOG_I("IWDG timeout reset!");
    }
    __HAL_RCC_CLEAR_RESET_FLAGS();  /* 清除复位标志 */

    /* Initialize all configured peripherals */
    bsp_gpio_init();
    bsp_dwt_init();
    bsp_uart_init();
    bsp_spi_init();
    bsp_i2c_init();
    bsp_iwdg_init();
    
    MX_TIM1_Init();
    HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
    MX_ADC1_Init();
    MX_ADC2_Init();
}

/**
 * @brief  System Clock Configuration
 * @param  None
 * @retval None
 */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV2;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }

  /* PCLK2 = 72 MHz，ADC 最高 14 MHz。DIV6 得到 12 MHz。 */
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}
/**
 * @brief  Initializes the Global MSP.
 * @param  None
 * @retval None
 */
void HAL_MspInit(void)
{
#if defined(STM32F1)
    __HAL_RCC_AFIO_CLK_ENABLE();
#else
    __HAL_RCC_SYSCFG_CLK_ENABLE();
#endif
    __HAL_RCC_PWR_CLK_ENABLE();
    
    /** NOJTAG: JTAG-DP Disabled and SW-DP Enabled
    */
    __HAL_AFIO_REMAP_SWJ_NOJTAG();

#ifdef UCPD1
    /** Disable the internal Pull-Up in Dead Battery pins of UCPD peripheral
    */
    HAL_PWREx_DisableUCPDDeadBattery();
#endif
}

/**
 * @brief  This function is executed in case of error occurrence.
 * @param  None
 * @retval None
 */
void Error_Handler(void)
{
    /* User can add his own implementation to report the HAL error return state */
    __disable_irq();
    while (1)
    {
    }
}

/**
 * @brief  RTT输出处理器
 * @param  msg
 * @param  len
 * @retval None
 */
static void rtt_output_handler(const char *msg, size_t len)
{
    SEGGER_RTT_Write(0, msg, len);
}

/**
 * @brief  Put a character to the stderr
 * @param  ch
 * @retval 返回值
 * \param[in]   ch  Character to output
 * \return          The character written, or -1 on write error.
 */
int stderr_putchar (int ch)
{
    SEGGER_RTT_PutChar(0, ch);
    return (-1);
}

/**
 * @brief  Put a character to the stdout
 * @param  ch
 * @retval 返回值
 * \param[in]   ch  Character to output
 * \return          The character written, or -1 on write error.
 */
int stdout_putchar (int ch)
{
    SEGGER_RTT_PutChar(0, ch);
    return (-1);
}

/* Private functions ---------------------------------------------------------*/

