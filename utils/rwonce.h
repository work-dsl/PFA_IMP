/**
  ******************************************************************************
  * @file        : rwonce.h
  * @brief       : 对变量做一次 volatile 读写，避免编译器合并访问
  ******************************************************************************
  */
#ifndef __RWONCE_H
#define __RWONCE_H

#define READ_ONCE(x) (*(const volatile typeof(x) *)&(x))

#define WRITE_ONCE(x, val)			        \
do {									    \
	*(volatile typeof(x) *)&(x) = (val);	\
} while (0)

#endif //__RWONCE_H

