/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : errno-base.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2026-12-31
 * @brief     : 通用错误码定义
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
#ifndef _ERRNO_BASE_H
#define _ERRNO_BASE_H

/** @defgroup 错误码定义
  * @{
  */
#define	EPERM                   1	/**< 操作不被允许 */
#define	ENOENT                  2	/**< 文件或目录不存在 */
#define	ESRCH		            3	/**< 进程不存在 */
#define	EINTR		            4	/**< 系统调用被中断 */
#define	EIO		                5	/**< 输入输出错误 */
#define	ENXIO		            6	/**< 设备或地址不存在 */
#define	E2BIG		            7	/**< 参数列表过长 */
#define	ENOEXEC		            8	/**< 可执行文件格式错误 */
#define	EBADF		            9	/**< 文件描述符无效 */
#define	ECHILD		            10	/**< 无子进程 */
#define	EAGAIN		            11	/**< 请重试 */
#define	ENOMEM		            12	/**< 内存不足 */
#define	EACCES		            13	/**< 权限不足 */
#define	EFAULT		            14	/**< 地址无效 */
#define	ENOTBLK		            15	/**< 需要块设备 */
#define	EBUSY		            16	/**< 设备或资源忙 */
#define	EEXIST		            17	/**< 文件已存在 */
#define	EXDEV		            18	/**< 跨设备链接 */
#define	ENODEV		            19	/**< 设备不存在 */
#define	ENOTDIR		            20	/**< 不是目录 */
#define	EISDIR		            21	/**< 目标是目录 */
#define	EINVAL		            22	/**< 参数无效 */
#define	ENFILE		            23	/**< 系统打开文件过多 */
#define	EMFILE		            24	/**< 进程打开文件过多 */
#define	ENOTTY		            25	/**< 不是终端设备 */
#define	ETXTBSY		            26	/**< 文本文件忙 */
#define	EFBIG		            27	/**< 文件过大 */
#define	ENOSPC		            28	/**< 设备无剩余空间 */
#define	ESPIPE		            29	/**< 非法定位 */
#define	EROFS		            30	/**< 只读文件系统 */
#define	EMLINK		            31	/**< 链接过多 */
#define	EPIPE		            32	/**< 管道破裂 */
#define	EDOM		            33	/**< 数学参数超出函数定义域 */
#define	ERANGE		            34	/**< 数学结果无法表示 */
#define ETIMEOUT                35  /**< 超时 */
#define ENOSYS                  36  /**< 系统调用号无效 */
#define ENOTSUPP                37  /**< 操作不受支持 */
#define	ENAMETOOLONG	        38	/**< 文件名过长 */
#define EUCLEAN                 117 /**< 结构需要清理（ECC 可纠正但超过阈值） */
/**
  * @}
  */

#endif
