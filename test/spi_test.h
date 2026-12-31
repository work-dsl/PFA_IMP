/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : spi_test.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-01-XX
 * @brief     : SPI test header file
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1. SPI framework test
 *
 *******************************************************************************
 */
#ifndef __SPI_TEST_H__
#define __SPI_TEST_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/

/* Exported types ------------------------------------------------------------*/

/* Exported constants --------------------------------------------------------*/

/* Exported macros -----------------------------------------------------------*/

/* Exported variables --------------------------------------------------------*/

/* Exported functions --------------------------------------------------------*/

int spi_test_init(void);

int spi_test_basic_rw(void);

int spi_test_message_transfer(void);

int spi_test_helper_functions(void);

int spi_test_multi_transfer(void);

int spi_test_loopback(void);

void spi_test_task(void);

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __SPI_TEST_H__ */
