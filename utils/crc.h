/**
  ******************************************************************************
  * @file        : crc.h
  * @author      : zhengjy
  * @version     : V1.0
  * @date        : 2025-06-01
  * @brief       : CRC-16 校验接口
  * @details     提供多项式 0x8005 与 0x1021 的 CRC-16 计算，以及 IBM、MAXIM、
  *              USB、MODBUS、CCITT、CCITT-FALSE、X25、XMODEM 等常用变体。
  *              0x8005（x^16 + x^15 + x^2 + 1）系列为反射算法，输入与输出均反转。
  *              0x1021（x^16 + x^12 + x^5 + 1）由 reversed 选择反射或正向算法。
  *              分段接口 *_update 不施加 xor_out，由 *_finalize 完成最终异或。
  *              本板自定义协议帧校验使用 crc16_modbus。
  * @attention   None
  ******************************************************************************
  * @history     :
  *         V1.0 : 1.提供 CRC-16 查表计算与常用变体封装
  ******************************************************************************
  */
#ifndef __CRC_H
#define __CRC_H

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
/* Exported define -----------------------------------------------------------*/

/* Exported typedef ----------------------------------------------------------*/
/* Exported macro ------------------------------------------------------------*/
/* Exported variable prototypes ----------------------------------------------*/
/* Exported function prototypes ----------------------------------------------*/

uint16_t crc16_8005(uint16_t init_value, uint16_t xor_out_value, 
                    const uint8_t *buffer, size_t len);
uint16_t crc16_1021(uint16_t init_value, uint16_t xor_out_value, bool reversed, 
                    const uint8_t *buffer, size_t len);

uint16_t crc16_8005_update(uint16_t crc, const uint8_t *buffer, size_t len);
uint16_t crc16_1021_update(uint16_t crc, bool reversed, 
                           const uint8_t *buffer, size_t len);

/**
 * @defgroup CRC16-IBM
 * @brief 多项式 0x8005，初值 0x0000，结果异或 0x0000，反射算法
 * @{
 */

/**
 * @brief 计算 CRC16-IBM
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_ibm(const uint8_t *buffer, size_t len)
{
    return crc16_8005(0x0000, 0x0000, buffer, len);
}

/**
 * @brief 取得 CRC16-IBM 分段计算初值
 * @return 初值 0x0000
 */
static inline uint16_t crc16_ibm_init(void)
{
    return 0x0000U;
}

/**
 * @brief 分段更新 CRC16-IBM
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_ibm_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_8005_update(crc, buffer, len);
}

/**
 * @brief 完成 CRC16-IBM 计算（异或 0x0000）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_ibm_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0x0000U);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-MAXIM
 * @brief 多项式 0x8005，初值 0x0000，结果异或 0xFFFF，反射算法
 * @{
 */
/**
 * @brief 计算 CRC16-MAXIM
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_maxim(const uint8_t *buffer, size_t len)
{
    return crc16_8005(0x0000, 0xFFFF, buffer, len);
}

/**
 * @brief 取得 CRC16-MAXIM 分段计算初值
 * @return 初值 0x0000
 */
static inline uint16_t crc16_maxim_init(void)
{
    return 0x0000U;
}

/**
 * @brief 分段更新 CRC16-MAXIM
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_maxim_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_8005_update(crc, buffer, len);
}

/**
 * @brief 完成 CRC16-MAXIM 计算（异或 0xFFFF）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_maxim_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0xFFFFU);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-USB
 * @brief 多项式 0x8005，初值 0xFFFF，结果异或 0xFFFF，反射算法
 * @{
 */
/**
 * @brief 计算 CRC16-USB
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_usb(const uint8_t *buffer, size_t len)
{
    return crc16_8005(0xFFFF, 0xFFFF, buffer, len);
}

/**
 * @brief 取得 CRC16-USB 分段计算初值
 * @return 初值 0xFFFF
 */
static inline uint16_t crc16_usb_init(void)
{
    return 0xFFFFU;
}

/**
 * @brief 分段更新 CRC16-USB
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_usb_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_8005_update(crc, buffer, len);
}

/**
 * @brief 完成 CRC16-USB 计算（异或 0xFFFF）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_usb_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0xFFFFU);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-MODBUS
 * @brief 多项式 0x8005，初值 0xFFFF，结果异或 0x0000，反射算法；本板自定义协议帧校验使用此变体
 * @{
 */
/**
 * @brief 计算 CRC16-MODBUS
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_modbus(const uint8_t *buffer, size_t len)
{
    return crc16_8005(0xFFFF, 0x0000, buffer, len);
}

/**
 * @brief 取得 CRC16-MODBUS 分段计算初值
 * @return 初值 0xFFFF
 */
static inline uint16_t crc16_modbus_init(void)
{
    return 0xFFFFU;
}

/**
 * @brief 分段更新 CRC16-MODBUS
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_modbus_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_8005_update(crc, buffer, len);
}

/**
 * @brief 完成 CRC16-MODBUS 计算（异或 0x0000）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_modbus_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0x0000U);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-CCITT
 * @brief 多项式 0x1021，初值 0x0000，结果异或 0x0000，反射算法
 * @{
 */
/**
 * @brief 计算 CRC16-CCITT
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_ccitt(const uint8_t *buffer, size_t len)
{
    return crc16_1021(0x0000, 0x0000, true, buffer, len);
}

/**
 * @brief 取得 CRC16-CCITT 分段计算初值
 * @return 初值 0x0000
 */
static inline uint16_t crc16_ccitt_init(void)
{
    return 0x0000U;
}

/**
 * @brief 分段更新 CRC16-CCITT
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_ccitt_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_1021_update(crc, true, buffer, len);
}

/**
 * @brief 完成 CRC16-CCITT 计算（异或 0x0000）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_ccitt_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0x0000U);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-CCITT-FALSE
 * @brief 多项式 0x1021，初值 0xFFFF，结果异或 0x0000，正向算法
 * @{
 */
/**
 * @brief 计算 CRC16-CCITT-FALSE
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_ccitt_false(const uint8_t *buffer, size_t len)
{
    return crc16_1021(0xFFFF, 0x0000, false, buffer, len);
}

/**
 * @brief 取得 CRC16-CCITT-FALSE 分段计算初值
 * @return 初值 0xFFFF
 */
static inline uint16_t crc16_ccitt_false_init(void)
{
    return 0xFFFFU;
}

/**
 * @brief 分段更新 CRC16-CCITT-FALSE
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_ccitt_false_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_1021_update(crc, false, buffer, len);
}

/**
 * @brief 完成 CRC16-CCITT-FALSE 计算（异或 0x0000）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_ccitt_false_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0x0000U);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-X25
 * @brief 多项式 0x1021，初值 0xFFFF，结果异或 0xFFFF，反射算法
 * @{
 */
/**
 * @brief 计算 CRC16-X25
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_x25(const uint8_t *buffer, size_t len)
{
    return crc16_1021(0xFFFF, 0xFFFF, true, buffer, len);
}

/**
 * @brief 取得 CRC16-X25 分段计算初值
 * @return 初值 0xFFFF
 */
static inline uint16_t crc16_x25_init(void)
{
    return 0xFFFFU;
}

/**
 * @brief 分段更新 CRC16-X25
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_x25_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_1021_update(crc, true, buffer, len);
}

/**
 * @brief 完成 CRC16-X25 计算（异或 0xFFFF）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_x25_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0xFFFFU);
}

/**
 * @}
 */

/**
 * @defgroup CRC16-XMODEM
 * @brief 多项式 0x1021，初值 0x0000，结果异或 0x0000，正向算法
 * @{
 */
/**
 * @brief 计算 CRC16-XMODEM
 * @param buffer 数据指针
 * @param len 字节数
 * @return CRC 值
 */
static inline uint16_t crc16_xmodem(const uint8_t *buffer, size_t len)
{
    return crc16_1021(0x0000, 0x0000, false, buffer, len);
}

/**
 * @brief 取得 CRC16-XMODEM 分段计算初值
 * @return 初值 0x0000
 */
static inline uint16_t crc16_xmodem_init(void)
{
    return 0x0000U;
}

/**
 * @brief 分段更新 CRC16-XMODEM
 * @param crc 当前 CRC 值
 * @param buffer 数据指针
 * @param len 字节数
 * @return 更新后的 CRC 值（未施加最终异或）
 */
static inline uint16_t crc16_xmodem_update(uint16_t crc, const uint8_t *buffer, size_t len)
{
    return crc16_1021_update(crc, false, buffer, len);
}

/**
 * @brief 完成 CRC16-XMODEM 计算（异或 0x0000）
 * @param crc 分段更新后的 CRC 值
 * @return 最终 CRC 值
 */
static inline uint16_t crc16_xmodem_finalize(uint16_t crc)
{
    return (uint16_t)(crc ^ 0x0000U);
}

/**
 * @}
 */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __CRC_H */
