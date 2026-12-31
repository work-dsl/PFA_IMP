/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_dwt.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-16
 * @brief     : STM32 DWT driver implementation
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.Initial version
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "bsp_dwt.h"
#include "bsp_conf.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
// 用于存储溢出次数，结合CYCCNT构成一个64位计数器
static volatile uint64_t g_dwt_overflow_cycles = 0;
// 上一次读取的CYCCNT值，用于判断溢出
static volatile uint32_t g_dwt_last_cyccnt = 0;

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  初始化DWT周期计数器
 * @param  None
 * @retval 0成功，-1表示当前内核（Cortex-M0/M0+）不支持DWT
 */
int32_t bsp_dwt_init(void)
{
    /* 检查内核是否支持DWT, Cortex-M0/M0+ 不支持 */ 
#if (__CORTEX_M < 3)
    return -1; // 不支持
#endif
    
    DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
    
    return 0;
}

/**
 * @brief  Gets the current value of the DWT cycle counter.
 * @param  None
 * @retval Current cycle count.
 */
uint32_t bsp_dwt_get_tick(void)
{
    return DWT->CYCCNT;
}

/**
 * @brief  检测CYCCNT溢出并累加高32位，供64位计时使用
 * @param  None
 * @retval None
 * @note  应在周期任务或SysTick中调用，避免两次调用间隔超过一次溢出周期
 */
void bsp_dwt_update_overflow_counter(void)
{
    uint32_t current_cyccnt = DWT->CYCCNT;
    
    /* 检查是否发生溢出 (当前值小于上一次的值) */
    if (current_cyccnt < g_dwt_last_cyccnt)
    {
        // 0x100000000ULL 表示 2^32
        g_dwt_overflow_cycles += 0x100000000ULL; 
    }
    
    g_dwt_last_cyccnt = current_cyccnt;
}

/**
 * @brief  读取自DWT启动以来的运行时间
 * @param  None
 * @retval 运行时间，单位秒
 */
double bsp_dwt_get_seconds(void)
{
    /* 为保证读取的原子性，临时禁用中断 */
    uint32_t primask = __get_PRIMASK();
    __disable_irq();

    uint32_t current_cyccnt = DWT->CYCCNT;
    uint64_t overflow_cycles = g_dwt_overflow_cycles;
    
    /* 再次检查溢出，防止在读取 g_dwt_overflow_cycles 和 DWT->CYCCNT 之间
     * 发生 SysTick 中断并且DWT恰好溢出。
     */
    if (current_cyccnt < g_dwt_last_cyccnt)
    {
        overflow_cycles += 0x100000000ULL;
    }

    __set_PRIMASK(primask);
    /* 恢复中断状态 */

    uint64_t total_cycles = overflow_cycles + current_cyccnt;

    return (double)total_cycles / SystemCoreClock;
}

/**
 * @brief  基于DWT周期计数的微秒忙等待延时
 * @param  time_us 延时时间，单位微秒
 * @retval None
 */
void bsp_dwt_delay_us(uint32_t time_us)
{
    uint32_t ticks_start = DWT->CYCCNT;
    
	uint32_t ticks_delay = time_us * (SystemCoreClock / 1000000);

    while ((DWT->CYCCNT - ticks_start) < ticks_delay)
    {
    }
}

/**
 * @brief  基于DWT周期计数的毫秒忙等待延时
 * @param  time_ms 延时时间，单位毫秒
 * @retval None
 */
void bsp_dwt_delay_ms(uint32_t time_ms)
{
    bsp_dwt_delay_us(1000 * time_ms);
}
/* Private functions ---------------------------------------------------------*/

/* End of bsp_dwt.c -----------------------------------------------------------------------*/
