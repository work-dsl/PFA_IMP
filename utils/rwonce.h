/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : rwonce.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 对变量做一次 volatile 读写，避免编译器合并访问
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
#ifndef __RWONCE_H
#define __RWONCE_H

#define READ_ONCE(x) (*(const volatile typeof(x) *)&(x))

#define WRITE_ONCE(x, val)			        \
do {									    \
	*(volatile typeof(x) *)&(x) = (val);	\
} while (0)

#endif //__RWONCE_H

