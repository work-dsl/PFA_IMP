/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : kfifo.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2024-07-16
 * @brief     : 内核风格 FIFO 实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */

/* Includes ------------------------------------------------------------------*/
#include "kfifo.h"
#include "errno-base.h"
#include "math/log2.h"
#include "math/minmax.h"
#include <string.h>

/* Private function prototypes -----------------------------------------------*/
static inline unsigned int kfifo_unused(const kfifo_t *fifo);
static void kfifo_copy_in(kfifo_t *fifo,
                          const void *src,
                          unsigned int len,
                          unsigned int off);
static void kfifo_copy_out(kfifo_t *fifo,
                           void *dst,
                           unsigned int len,
                           unsigned int off);

/* Exported functions --------------------------------------------------------*/

/**
 * @brief  初始化 FIFO 缓冲区
 * @param  fifo 待初始化的 FIFO 结构体指针
 * @param  buffer 存储缓冲区指针
 * @param  size 存储缓冲区字节数
 * @param  esize 每个元素的字节数
 * @retval 0       成功
 * @retval -EINVAL 参数无效
 */
int kfifo_init(kfifo_t *fifo,
               void *buffer,
               unsigned int size,
               unsigned int esize)
{
	size /= esize;

	if (!is_power_of_2(size))
		size = rounddown_pow_of_two(size);

	fifo->in = 0;
	fifo->out = 0;
	fifo->esize = esize;
	fifo->data = buffer;

	if (size < 2) {
		fifo->mask = 0;
		return -EINVAL;
	}
	fifo->mask = size - 1;

    return 0;
}

/**
 * @brief  向 FIFO 写入数据
 * @param  fifo FIFO 结构体指针
 * @param  buf 待写入数据指针（按元素计）
 * @param  len 待写入元素个数
 * @retval 实际写入的元素个数
 */
unsigned int kfifo_in(kfifo_t *fifo, const void *buf, unsigned int len)
{
	unsigned int l;

	l = kfifo_unused(fifo);
	if (len > l)
		len = l;

	kfifo_copy_in(fifo, buf, len, fifo->in);
	fifo->in += len;
	return len;
}

/**
 * @brief  在关中断保护下向 FIFO 写入数据
 * @param  fifo FIFO 结构体指针
 * @param  buf 待写入数据指针（按元素计）
 * @param  len 待写入元素个数
 * @retval 实际写入的元素个数
 */
unsigned int kfifo_in_locked(kfifo_t *fifo, const void *buf, unsigned int len)
{
    unsigned int ret;
    uint32_t primask;

    primask = __get_PRIMASK();
    __disable_irq();
    ret = kfifo_in(fifo, buf, len);
    __set_PRIMASK(primask);

    return ret;
}

/**
 * @brief  窥视 FIFO 数据但不取出
 * @param  fifo FIFO 结构体指针
 * @param  buf 输出缓冲区指针（按元素计）
 * @param  len 要窥视的元素个数
 * @retval 实际拷贝的元素个数
 */
unsigned int kfifo_out_peek(kfifo_t *fifo, void *buf, unsigned int len)
{
	unsigned int l;

	l = fifo->in - fifo->out;
	if (len > l)
		len = l;

	kfifo_copy_out(fifo, buf, len, fifo->out);
	return len;
}

/**
 * @brief  获取当前可线性读取的长度
 * @param  fifo FIFO 结构体指针
 * @param  tail 返回线性可读起始位置（元素索引），可为 NULL
 * @param  n 请求读取的元素个数
 * @retval 到数据末尾或缓冲区末尾为止的可读元素个数
 * @note  仅有一个并发读者和一个并发写者时，使用本函数无需额外加锁。
 */
unsigned int kfifo_out_linear(kfifo_t *fifo,
                              unsigned int *tail,
                              unsigned int n)
{
	unsigned int size = fifo->mask + 1;
	unsigned int off = fifo->out & fifo->mask;

	if (tail)
		*tail = off;

	return min3(n, fifo->in - fifo->out, size - off);
}

/**
 * @brief  从 FIFO 取出数据
 * @param  fifo FIFO 结构体指针
 * @param  buf 输出缓冲区指针（按元素计）
 * @param  len 要取出的元素个数
 * @retval 实际拷贝的元素个数
 */
unsigned int kfifo_out(kfifo_t *fifo, void *buf, unsigned int len)
{
	len = kfifo_out_peek(fifo, buf, len);
	fifo->out += len;
	return len;
}

/**
 * @brief  在关中断保护下从 FIFO 取出数据
 * @param  fifo FIFO 结构体指针
 * @param  buf 输出缓冲区指针（按元素计）
 * @param  len 要取出的元素个数
 * @retval 实际拷贝的元素个数
 */
unsigned int kfifo_out_locked(kfifo_t *fifo, void *buf, unsigned int len)
{
    unsigned int ret;
    uint32_t primask;

    primask = __get_PRIMASK();
    __disable_irq();
    ret = kfifo_out(fifo, buf, len);
    __set_PRIMASK(primask);

    return ret;
}

/**
 * @brief  在关中断保护下获取当前可线性读取的长度
 * @param  fifo FIFO 结构体指针
 * @param  tail 返回线性可读起始位置（元素索引），可为 NULL
 * @param  n 请求读取的元素个数
 * @retval 到数据末尾或缓冲区末尾为止的可读元素个数
 */
unsigned int kfifo_out_linear_locked(kfifo_t *fifo,
                                     unsigned int *tail,
                                     unsigned int n)
{
    unsigned int ret;
    uint32_t primask;

    primask = __get_PRIMASK();
    __disable_irq();
    ret = kfifo_out_linear(fifo, tail, n);
    __set_PRIMASK(primask);

    return ret;
}

/* Private functions ---------------------------------------------------------*/

/**
 * @brief  获取 FIFO 剩余空闲元素个数
 * @param  fifo FIFO 结构体指针
 * @retval FIFO 中未使用的元素个数
 */
static inline unsigned int kfifo_unused(const kfifo_t *fifo)
{
	return (fifo->mask + 1) - (fifo->in - fifo->out);
}

/**
 * @brief  将数据拷入 FIFO 缓冲区
 * @param  fifo FIFO 结构体指针
 * @param  src 源缓冲区指针（按元素计）
 * @param  len 要拷贝的元素个数
 * @param  off 目标缓冲区内偏移（按元素计）
 * @retval None
 * @details  处理环形回绕，并用内存屏障保证数据一致性。
 */
static void kfifo_copy_in(kfifo_t *fifo,
                          const void *src,
                          unsigned int len,
                          unsigned int off)
{
	unsigned int size = fifo->mask + 1;
	unsigned int esize = fifo->esize;
	unsigned int l;

	off &= fifo->mask;
	if (esize != 1) {
		off *= esize;
		size *= esize;
		len *= esize;
	}
	l = min(len, size - off);

	memcpy(fifo->data + off, src, l);
	memcpy(fifo->data, src + l, len - l);

    /* 在递增 fifo->in 之前，确保 FIFO 中的数据已经写完 */
    __DMB();
}

/**
 * @brief  从 FIFO 缓冲区拷出数据
 * @param  fifo FIFO 结构体指针
 * @param  dst 目标缓冲区指针（按元素计）
 * @param  len 要拷贝的元素个数
 * @param  off 源缓冲区内偏移（按元素计）
 * @retval None
 * @details  处理环形回绕，并用内存屏障保证数据一致性。
 */
static void kfifo_copy_out(kfifo_t *fifo,
                           void *dst,
                           unsigned int len,
                           unsigned int off)
{
	unsigned int size = fifo->mask + 1;
	unsigned int esize = fifo->esize;
	unsigned int l;

	off &= fifo->mask;
	if (esize != 1) {
		off *= esize;
		size *= esize;
		len *= esize;
	}
	l = min(len, size - off);

	memcpy(dst, fifo->data + off, l);
	memcpy(dst + l, fifo->data, len - l);

    /* 在递增 fifo->out 之前，确保数据已经拷贝完成 */
    __DMB();
}

/**************************** End of file *************************************/
