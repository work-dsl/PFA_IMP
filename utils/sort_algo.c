/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : sort_algo.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-06-01
 * @brief     : 通用排序算法实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "sort_algo.h"
#include <string.h>
#include <stdlib.h>  /* 用于 malloc 与 free */

/* Private typedef -----------------------------------------------------------*/
/* Private define ------------------------------------------------------------*/
#define INSERTION_SORT_THRESHOLD 16  /* 小数组改用插入排序的阈值 */
#define STACK_BUFFER_SIZE 128       /* 小元素交换用的栈上缓冲大小 */

/* Private macro -------------------------------------------------------------*/
/* Private variables ---------------------------------------------------------*/
static uint8_t temp_buffer[STACK_BUFFER_SIZE];  /* 小元素交换用的静态缓冲 */

/* Private function prototypes -----------------------------------------------*/
static void swap_bytes(void *a, void *b, size_t size);
static void quick_sort_internal(void *base, size_t lo, size_t hi, size_t size, sort_compare_func_t compare_func);
static void merge(void *base, void *temp, size_t lo, size_t mid, size_t hi, size_t size, sort_compare_func_t compare_func);
static void merge_sort_internal(void *base, void *temp, size_t lo, size_t hi, size_t size, sort_compare_func_t compare_func);

/**
 * @brief  将节点插入已排序链表
 * @param  head 链表头指针
 * @param  new_node 待插入节点
 * @param  compare_func 节点比较函数
 * @retval None
 * @details  逐个插入，适合较小链表。时间复杂度：O(n)
 */
void sorted_insert_list(list_t *head, list_t *new_node, sort_compare_func_t compare_func)
{
    list_t *current;

    /* 空链表，或新节点应插在头节点之后的第一个位置之前 */
    if (list_empty(head) || compare_func((const void *)new_node, (const void *)head->next) < 0) {
        list_add(new_node, head);
        return;
    }

    /* 查找插入位置 */
    list_for_each(current, head) {
        /* 跳过头节点 */
        if (current == head) {  /* 用直接比较代替 list_is_head */
            continue;
        }

        /* 已到达链表末尾 */
        if (current->next == head) {
            list_add(new_node, current);
            return;
        }

        /* 新节点应插在下一节点之前 */
        if (compare_func((const void *)new_node, (const void *)current->next) < 0) {
            list_add(new_node, current);
            return;
        }
    }

    /* 落到此处则追加到链表尾 */
    list_add_tail(new_node, head);
}

/**
 * @brief  交换两处内存中的字节
 * @param  a 第一处内存
 * @param  b 第二处内存
 * @param  size 每个元素的字节数
 * @retval None
 */
static void swap_bytes(void *a, void *b, size_t size)
{
    uint8_t *pa = (uint8_t *)a;
    uint8_t *pb = (uint8_t *)b;

    if (a == b) return;

    if (size <= STACK_BUFFER_SIZE) {
        /* 小元素使用静态缓冲交换 */
        memcpy(temp_buffer, pa, size);
        memcpy(pa, pb, size);
        memcpy(pb, temp_buffer, size);
    } else {
        /* 较大元素尽量按字宽交换 */
        size_t i = 0;

        /* 尽可能先对齐到字边界 */
        while (i < size && ((uintptr_t)(pa + i) & (sizeof(size_t) - 1))) {
            uint8_t t = pa[i];
            pa[i] = pb[i];
            pb[i] = t;
            i++;
        }

        /* 主体按字宽交换 */
        while (i + sizeof(size_t) <= size) {
            size_t t = *(size_t *)(pa + i);
            *(size_t *)(pa + i) = *(size_t *)(pb + i);
            *(size_t *)(pb + i) = t;
            i += sizeof(size_t);
        }

        /* 处理剩余字节 */
        while (i < size) {
            uint8_t t = pa[i];
            pa[i] = pb[i];
            pb[i] = t;
            i++;
        }
    }
}

/**
 * @brief  使用插入排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 * @details  插入排序适合小数组或基本有序数组。
 * 最坏时间复杂度 O(n²)，最好 O(n)
 */
void insertion_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func)
{
    uint8_t *p = (uint8_t *)base;
    size_t i, j;

    /* 空数组或单元素数组无需排序 */
    if (nmemb <= 1) return;

    for (i = 1; i < nmemb; i++) {
        for (j = i; j > 0; j--) {
            uint8_t *current = p + (j * size);
            uint8_t *prev = p + ((j - 1) * size);

            if (compare_func(prev, current) > 0) {
                swap_bytes(prev, current, size);
            } else {
                /* 已有序，停止比较 */
                break;
            }
        }
    }
}

/**
 * @brief  使用快速排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 * @details  快速排序适合较大数组。
 * 平均时间复杂度 O(n log n)，最坏 O(n²)
 */
void quick_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func)
{
    /* 空数组或单元素数组无需排序 */
    if (nmemb <= 1) return;

    quick_sort_internal(base, 0, nmemb - 1, size, compare_func);
}

/**
 * @brief  带优化的快速排序内部实现
 * @param  base 待排序数组指针
 * @param  lo 下标下限
 * @param  hi 下标上限
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 */
static void quick_sort_internal(void *base, size_t lo, size_t hi, size_t size, sort_compare_func_t compare_func)
{
    while (lo < hi) {
        /* 小区间改用插入排序 */
        if (hi - lo < INSERTION_SORT_THRESHOLD) {
            insertion_sort((uint8_t *)base + lo * size, hi - lo + 1, size, compare_func);
            return;
        }

        uint8_t *p = (uint8_t *)base;

        /* 取三数中值作为枢轴 */
        size_t mid = lo + (hi - lo) / 2;
        uint8_t *pl = p + lo * size;
        uint8_t *pm = p + mid * size;
        uint8_t *ph = p + hi * size;

        if (compare_func(pl, pm) > 0) swap_bytes(pl, pm, size);
        if (compare_func(pm, ph) > 0) swap_bytes(pm, ph, size);
        if (compare_func(pl, pm) > 0) swap_bytes(pl, pm, size);

        /* 将枢轴移到末端 */
        swap_bytes(pm, ph, size);
        uint8_t *pivot = ph;

        /* 分区 */
        size_t i = lo;
        size_t j;

        for (j = lo; j < hi; j++) {
            uint8_t *element = p + (j * size);
            if (compare_func(element, pivot) <= 0) {
                uint8_t *current = p + (i * size);
                swap_bytes(current, element, size);
                i++;
            }
        }

        uint8_t *current = p + (i * size);
        swap_bytes(current, pivot, size);

        /* 递归处理较短分区，较长分区改为循环 */
        if (i - lo < hi - i) {
            quick_sort_internal(base, lo, i - 1, size, compare_func);
            lo = i + 1;  /* 消除尾递归 */
        } else {
            quick_sort_internal(base, i + 1, hi, size, compare_func);
            hi = i - 1;  /* 消除尾递归 */
        }
    }
}

/**
 * @brief  使用归并排序对数组排序
 * @param  base 待排序数组指针
 * @param  nmemb 元素个数
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 * @details  归并排序稳定，时间复杂度保证为 O(n log n)。
 */
void merge_sort(void *base, size_t nmemb, size_t size, sort_compare_func_t compare_func)
{
    /* 空数组或单元素数组无需排序 */
    if (nmemb <= 1) return;

    /* 分配临时缓冲 */
    void *temp = malloc(nmemb * size);
    if (!temp) {
        /* 分配失败时回退到插入排序 */
        insertion_sort(base, nmemb, size, compare_func);
        return;
    }

    merge_sort_internal(base, temp, 0, nmemb - 1, size, compare_func);

    /* 释放临时缓冲 */
    free(temp);
}

/**
 * @brief  归并排序内部实现
 * @param  base 待排序数组指针
 * @param  temp 临时缓冲
 * @param  lo 下标下限
 * @param  hi 下标上限
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 */
static void merge_sort_internal(void *base, void *temp, size_t lo, size_t hi, size_t size, sort_compare_func_t compare_func)
{
    if (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;

        /* 递归排序左右两半 */
        merge_sort_internal(base, temp, lo, mid, size, compare_func);
        merge_sort_internal(base, temp, mid + 1, hi, size, compare_func);

        /* 合并已排序的两半 */
        merge(base, temp, lo, mid, hi, size, compare_func);
    }
}

/**
 * @brief  合并两个已排序子数组
 * @param  base 数组指针
 * @param  temp 临时缓冲
 * @param  lo 第一个子数组起始下标
 * @param  mid 第一个子数组结束下标
 * @param  hi 第二个子数组结束下标
 * @param  size 每个元素的大小
 * @param  compare_func 元素比较函数
 * @retval None
 */
static void merge(void *base, void *temp, size_t lo, size_t mid, size_t hi, size_t size, sort_compare_func_t compare_func)
{
    uint8_t *p = (uint8_t *)base;
    uint8_t *t = (uint8_t *)temp;
    size_t i, j, k;

    /* 将两段拷入临时数组 */
    memcpy(t + (lo * size), p + (lo * size), (hi - lo + 1) * size);

    /* 设置合并指针 */
    i = lo;         /* 第一个子数组下标 */
    j = mid + 1;    /* 第二个子数组下标 */
    k = lo;         /* 合并结果下标 */

    /* 将两段合并回原数组 */
    while (i <= mid && j <= hi) {
        if (compare_func(t + (i * size), t + (j * size)) <= 0) {
            memcpy(p + (k * size), t + (i * size), size);
            i++;
        } else {
            memcpy(p + (k * size), t + (j * size), size);
            j++;
        }
        k++;
    }

    /* 拷贝第一个子数组剩余元素 */
    while (i <= mid) {
        memcpy(p + (k * size), t + (i * size), size);
        i++;
        k++;
    }

    /* 第二个子数组剩余元素已在正确位置，无需再拷贝 */
}
