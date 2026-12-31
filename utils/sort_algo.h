/**
  ******************************************************************************
  * @file        : sort_algo.h
  * @author      : ZJY
  * @version     : V1.0
  * @date        : 2025-06-01
  * @brief       : 通用排序算法接口
  * @attention   : None
  ******************************************************************************
  */

#ifndef __SORT_ALGO_H
#define __SORT_ALGO_H

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include "my_list.h"

/* Exported types ------------------------------------------------------------*/
/**
 * @brief 通用比较函数类型
 * @param a 第一个比较元素
 * @param b 第二个比较元素
 * @return a < b 时小于 0，相等时为 0，a > b 时大于 0
 */
typedef int (*sort_compare_func_t)(const void *a, const void *b);

/**
 * @brief 通用交换函数类型
 * @param a 第一个待交换元素
 * @param b 第二个待交换元素
 */
typedef void (*sort_swap_func_t)(void *a, void *b);

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  将节点插入已排序链表
 * @param  head 链表头指针
 * @param  new_node 待插入节点
 * @param  compare_func 节点比较函数
 * @retval 无
 */
void sorted_insert_list(list_t *head, list_t *new_node, sort_compare_func_t compare_func);

/**
 * @brief  使用插入排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval 无
 */
void insertion_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func);

/**
 * @brief  使用快速排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval 无
 */
void quick_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func);

/**
 * @brief  使用归并排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval 无
 */
void merge_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __SORT_ALGO_H */
