/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : atomic.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-01
 * @brief     : 原子操作实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 原子操作实现
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "atomic.h"

/* 核心头文件 */
#if defined(__ARM_ARCH)
    #include "cmsis_compiler.h"
#else
    /* 其他架构 */
#endif
/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  原子读取 32 位值
 * @param  ptr 目标地址
 * @retval 当前值
 */
atomic_t hw_atomic_load(volatile atomic_t *ptr)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子写入 32 位值
 * @param  ptr 目标地址
 * @param  val 写入值
 * @retval None
 */
void hw_atomic_store(volatile atomic_t *ptr, atomic_t val)
{
    do
    {
        __LDREXW(ptr);
    } while ((__STREXW(val, ptr)) != 0U);
}

/**
 * @brief  原子加法，返回加之前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_add(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval + val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子减法，返回减之前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_sub(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval - val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子按位与，返回操作前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_and(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval & val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子按位或，返回操作前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_or(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval | val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子按位异或，返回操作前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_xor(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(oldval ^ val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子交换，返回交换前的值
 * @param  ptr
 * @param  val
 * @retval 返回值
 */
atomic_t hw_atomic_exchange(volatile atomic_t *ptr, atomic_t val)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(val, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子清除标志
 * @param  ptr
 * @retval None
 */
void hw_atomic_flag_clear(volatile atomic_t *ptr)
{
    do
    {
        __LDREXW(ptr);
    } while ((__STREXW(0, ptr)) != 0U);
}

/**
 * @brief  原子测试并置位标志，返回操作前的值
 * @param  ptr
 * @retval 返回值
 */
atomic_t hw_atomic_flag_test_and_set(volatile atomic_t *ptr)
{
    atomic_t oldval;
    do
    {
        oldval = __LDREXW(ptr);
    } while ((__STREXW(1, ptr)) != 0U);
    return oldval;
}

/**
 * @brief  原子比较并交换；失败时把当前值写回 old
 * @param  ptr
 * @param  old
 * @param  new
 * @retval 成功返回 1，失败返回 0
 */
atomic_t hw_atomic_compare_exchange_strong(volatile atomic_t *ptr, atomic_t *old, atomic_t new)
{
    atomic_t result;
    atomic_t temp = *old;
    do
    {
        result = __LDREXW(ptr);
        if (result != temp)
        {
            *old = result;
            __STREXW(result, ptr);
            break;
        }
    } while ((__STREXW(new, ptr)) != 0U);
    return (result == temp);
}
/* Private functions ---------------------------------------------------------*/

