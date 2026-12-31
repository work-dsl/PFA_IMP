/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : log2.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 以 2 为底的整数对数与 2 的幂相关运算
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
#include <stdbool.h>
#include <cmsis_compiler.h>

#ifndef __LOG2_H__
#define __LOG2_H__

/**
 * @brief  check if a value is a power of two
 * @param  n the value to check
 * @retval true if @n is a power of 2, otherwise false.
 * @details  Determine whether some value is a power of two, where zero is
 * *not* considered a power of two.
 */
static inline __attribute__((const))
bool is_power_of_2(unsigned int n)
{
    return (n != 0 && ((n & (n - 1)) == 0));
}

/**
 * @brief  round up to nearest power of two
 * @param  n value to round up
 * @retval 返回值
 */
static inline __attribute__((const))
unsigned int roundup_pow_of_two(unsigned int n)
{
    if (n <= 1)
        return 1;

    return 1U << (32 - __CLZ(n - 1)); /* __clz 是前导零计数指令 */
}

/**
 * @brief  round down to nearest power of two
 * @param  n value to round down
 * @retval 返回值
 */
static inline __attribute__((const))
unsigned int rounddown_pow_of_two(unsigned int n)
{
	return 1U << ((32 - __CLZ(n)) - 1);
}

/**
 * @brief  log base 2 of 32-bit or a 64-bit unsigned value
 * @param  n parameter
 * @retval 返回值
 * @details  constant-capable log of base 2 calculation
 * - this can be used to initialise global variables from constant data, hence
 * the massive ternary operator construction
 *
 * selects the appropriately-sized optimised version depending on sizeof(n)
 */
static inline uint32_t ilog2(uint32_t n) {
    return 31 - __CLZ(n);
}
#endif //__LOG2_H__

