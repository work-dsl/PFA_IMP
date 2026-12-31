/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : kfifo.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-06-01
 * @brief     : 内核风格 FIFO 头文件
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始实现
 *
 *******************************************************************************
 */
#ifndef KFIFO_H
#define KFIFO_H

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stddef.h>
#include <stdint.h>

/* Exported typedef ----------------------------------------------------------*/
/**
 * @brief FIFO 缓冲区结构体
 * @details 表示支持可变元素大小的环形缓冲区（FIFO）。
 */
typedef struct
{
    volatile unsigned int in;    /**< 写入索引 */
    volatile unsigned int out;   /**< 读出索引 */
    unsigned int          mask;  /**< 容量掩码（容量 - 1） */
    unsigned int          esize; /**< 元素大小（字节） */
    void                 *data;  /**< 缓冲区数据指针 */
} kfifo_t;

/* Inline helpers (replace non-MISRA macros) ---------------------------------*/

/**
 * @brief  检查 FIFO 是否已初始化
 * @param  fifo 待检查的 FIFO 结构体指针
 * @retval 已初始化返回 1U，否则返回 0U
 * @note  假定使用前已将 FIFO 清零
 */
static inline uint8_t kfifo_initialized(const kfifo_t *fifo)
{
    return (fifo->mask != 0U) ? 1U : 0U;
}

/**
 * @brief  获取 FIFO 的元素大小
 * @param  fifo FIFO 结构体指针
 * @retval 每个元素的字节数
 */
static inline unsigned int kfifo_esize(const kfifo_t *fifo)
{
    return fifo->esize;
}

/**
 * @brief  获取 FIFO 可容纳的元素总数
 * @param  fifo FIFO 结构体指针
 * @retval FIFO 可容纳的元素个数
 */
static inline unsigned int kfifo_size(const kfifo_t *fifo)
{
    return fifo->mask + 1U;
}

/**
 * @brief  复位 FIFO，清空全部内容
 * @param  fifo 待复位的 FIFO 结构体指针
 * @retval None
 * @warning  仅在独占访问或确认无其他执行流正在访问该 FIFO 时调用。
 */
static inline void kfifo_reset(kfifo_t *fifo)
{
    fifo->in  = 0U;
    fifo->out = 0U;
}

/**
 * @brief  将读出指针移到写入指针，丢弃全部已存内容
 * @param  fifo FIFO 结构体指针
 * @retval None
 * @note  仅在单读者且由读者调用时安全。
 */
static inline void kfifo_reset_out(kfifo_t *fifo)
{
    fifo->out = fifo->in;
}

/**
 * @brief  获取 FIFO 中已使用的元素个数
 * @param  fifo FIFO 结构体指针
 * @retval 当前已存储的元素个数
 */
static inline unsigned int kfifo_len(const kfifo_t *fifo)
{
    return fifo->in - fifo->out;
}

/**
 * @brief  检查 FIFO 是否为空
 * @param  fifo FIFO 结构体指针
 * @retval 为空返回 1U，否则返回 0U
 */
static inline uint8_t kfifo_is_empty(const kfifo_t *fifo)
{
    return (fifo->in == fifo->out) ? 1U : 0U;
}

/**
 * @brief  检查 FIFO 是否已满
 * @param  fifo FIFO 结构体指针
 * @retval 已满返回 1U，否则返回 0U
 */
static inline uint8_t kfifo_is_full(const kfifo_t *fifo)
{
    return (kfifo_len(fifo) > fifo->mask) ? 1U : 0U;
}

/**
 * @brief  获取 FIFO 剩余可写入的元素个数
 * @param  fifo FIFO 结构体指针
 * @retval 仍可写入的元素个数
 */
static inline unsigned int kfifo_avail(const kfifo_t *fifo)
{
    return kfifo_size(fifo) - kfifo_len(fifo);
}

/**
 * @brief  跳过指定数量的待读出元素
 * @param  fifo FIFO 结构体指针
 * @param  count 要跳过的元素个数
 * @retval None
 */
static inline void kfifo_skip_count(kfifo_t *fifo, unsigned int count)
{
    fifo->out += count;
}

/**
 * @brief  跳过一个待读出元素
 * @param  fifo FIFO 结构体指针
 * @retval None
 */
static inline void kfifo_skip(kfifo_t *fifo)
{
    kfifo_skip_count(fifo, 1U);
}

/* Exported function prototypes ----------------------------------------------*/
int          kfifo_init             (kfifo_t *fifo,
                                     void *buffer,
                                     unsigned int size,
                                     unsigned int esize);
                                     
unsigned int kfifo_in               (kfifo_t *fifo,
                                     const void *buf,
                                     unsigned int len);
                                     
unsigned int kfifo_in_locked        (kfifo_t *fifo,
                                     const void *buf,
                                     unsigned int len);
                                     
unsigned int kfifo_out              (kfifo_t *fifo,
                                     void *buf,
                                     unsigned int len);
                                     
unsigned int kfifo_out_locked       (kfifo_t *fifo,
                                     void *buf,
                                     unsigned int len);
                                     
unsigned int kfifo_out_peek         (kfifo_t *fifo,
                                     void *buf,
                                     unsigned int len);
                                     
unsigned int kfifo_out_linear       (kfifo_t *fifo,
                                     unsigned int *tail,
                                     unsigned int n);
                                     
unsigned int kfifo_out_linear_locked(kfifo_t *fifo,
                                     unsigned int *tail,
                                     unsigned int n);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* KFIFO_H */
