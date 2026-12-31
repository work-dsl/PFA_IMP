/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : bsp_conf.h
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-10-16
 * @brief     : BSP configuration file
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.Initial version
 *
 *******************************************************************************
 */
#ifndef __BSP_CONF_H__
#define __BSP_CONF_H__

#ifdef __cplusplus
 extern "C" {
#endif /* __cplusplus */

/* Includes ------------------------------------------------------------------*/

/* Exported define -----------------------------------------------------------*/
/* 芯片选择 */
#define SOC_SERIES_STM32F1              /**< 目标芯片系列：STM32F1 */

#if defined(SOC_SERIES_STM32F1)
    #include "stm32f1xx.h"
    #define EXPECT_SYSTEM_CLOCK_FREQ    (72000000U) /**< 期望系统时钟频率，单位Hz */
#elif defined(SOC_SERIES_STM32F4)
    #include "stm32f4xx.h"
#elif defined(STM32G4)
    #include "stm32g4xx.h"
#else
#error "Please select first the soc series used in your application!"    
#endif

#if defined(USE_FULL_LL_DRIVER)
    #include "stm32f1xx_ll_adc.h"
    #include "stm32f1xx_ll_bus.h"
    #include "stm32f1xx_ll_cortex.h"
    #include "stm32f1xx_ll_crc.h"
    #include "stm32f1xx_ll_dac.h"
    #include "stm32f1xx_ll_dma.h"
    #include "stm32f1xx_ll_exti.h"
    #include "stm32f1xx_ll_fsmc.h"
    #include "stm32f1xx_ll_gpio.h"
    #include "stm32f1xx_ll_i2c.h"
    #include "stm32f1xx_ll_iwdg.h"
    #include "stm32f1xx_ll_pwr.h"
    #include "stm32f1xx_ll_rcc.h"
    #include "stm32f1xx_ll_rtc.h"
    #include "stm32f1xx_ll_sdmmc.h"
    #include "stm32f1xx_ll_spi.h"
    #include "stm32f1xx_ll_system.h"
    #include "stm32f1xx_ll_tim.h"
    #include "stm32f1xx_ll_usart.h"
    #include "stm32f1xx_ll_usb.h"
    #include "stm32f1xx_ll_utils.h"
    #include "stm32f1xx_ll_wwdg.h"
#endif

/* 外设宏定义 */
/* 内部 flash 宏定义 */
#if defined(STM32F1)
    #define STM32_FLASH_PAGE_NUM        (128UL)      /* F1系列总页数（根据实际芯片修改） */
    #define STM32_FLASH_USE_NUM         (16)         /* 使用的最后的 page/sector 数量 */
    #define STM32_FLASH_START_ADDR      (FLASH_BASE + (STM32_FLASH_PAGE_NUM - STM32_FLASH_USE_NUM) * FLASH_PAGE_SIZE)
    #define STM32_FLASH_END_ADDR        (FLASH_BASE + (STM32_FLASH_PAGE_NUM * FLASH_PAGE_SIZE) - 1)
    #define STM32_FLASH_ERASE_SIZE      FLASH_PAGE_SIZE
    #define STM32_FLASH_WRITE_UNIT      2            /* F1按半字（2字节）编程 */

#elif defined(SOC_SERIES_STM32F4)
    #define STM32_FLASH_SECTOR_NUM      (12UL)       /* F4系列总扇区数（根据实际芯片修改） */
    #define STM32_FLASH_USE_SECTORS     (2)          /* 使用的最后的扇区数量 */
    #define STM32_FLASH_START_ADDR      (0x080E0000) /* Sector 11起始地址（根据实际修改） */
    #define STM32_FLASH_END_ADDR        (0x080FFFFF) /* Flash末尾地址 */
    #define STM32_FLASH_ERASE_SIZE      (128*1024)   /* 最小擦除单元（扇区大小） */
    #define STM32_FLASH_WRITE_UNIT      4            /* F4按字（4字节）编程 */

#elif defined(STM32G4)
    #define STM32_FLASH_PAGE_NUM        (64UL)       /* G4系列总页数（根据实际芯片修改） */
    #define STM32_FLASH_USE_NUM         (16)         /* 使用的最后的 page/sector 数量 */
    #define STM32_FLASH_START_ADDR      (FLASH_BASE + (STM32_FLASH_PAGE_NUM - STM32_FLASH_USE_NUM) * FLASH_PAGE_SIZE)
    #define STM32_FLASH_END_ADDR        (FLASH_BASE + (STM32_FLASH_PAGE_NUM * FLASH_PAGE_SIZE) - 1)
    #define STM32_FLASH_ERASE_SIZE      FLASH_PAGE_SIZE
    #define STM32_FLASH_WRITE_UNIT      8            /* G4按双字（8字节）编程 */
#else
    #error "Please define STM32 Flash configuration for your MCU series!"
#endif

/* ============================================================================
 * 内部 Flash 应用数据存储布局（MTD 偏移，相对 STM32_FLASH_START_ADDR）
 * ============================================================================
 * page 0: board_info_t（见 data_mgmt）
 * page 2+: 阻抗校准系数（cal_short / cal_open）
 * 0x1800: 负极板看门狗上限 + 贴靠已校准标志（与 0x1000 分属不同 2KB 页）
 * 注：0x1000 在 1KB/2KB 页大小下均为页边界，与 board_info(page0) 物理分页，
 *     互不影响擦除。
 */
#define IMP_CAL_DATA_BASE_ADDR         (0x00001000U)           /**< 阻抗校准数据MTD偏移 */
#define IMP_CAL_DATA_MAGIC_NUM         (0xCC55CC55CC55CCAAULL) /**< 阻抗校准数据魔数 */
#define NEG_PAD_CAL_DATA_BASE_ADDR     (0x00001800U)           /**< 负极板校准数据MTD偏移 */
#define NEG_PAD_CAL_DATA_MAGIC_NUM     (0xA55A5AA5A55A5AA5ULL) /**< 负极板校准数据魔数 */

/* ============================================================================
 * GPIO 引脚配置
 * ============================================================================
 */
#define LED_PIN_ID                      (45)    /* PC13 */

#define AD5940_CS_PIN_ID                (4)     /* PA4 */
#define AD5940_RST_PIN_ID               (17)    /* PB1 */
#define AD5940_GPIO0_INT                (36)    /* PC4 */

#define TCA6424_INT_PIN_ID              (20)    /* PB4 */
#define TCA6424_RST_PIN_ID              (21)    /* PB5 */

/* ============================================================================
 * UART使能配置
 * ============================================================================
 */
#define BSP_USING_UART1                 /**< 使能UART1 */
#define BSP_UART1_RX_USING_DMA          /**< UART1接收使用DMA */
#define BSP_UART1_TX_USING_DMA          /**< UART1发送使用DMA */
#define BSP_USING_UART3                 /**< 使能UART3 */
#define BSP_USING_UART5                 /**< 使能UART5 */

/* ============================================================================
 * UART1 配置
 * ============================================================================
 */
#ifdef BSP_USING_UART1
    #define BSP_UART1_TX_PORT               GPIOA      /**< UART1 TX端口 */
    #define BSP_UART1_TX_PIN                GPIO_PIN_9 /**< UART1 TX引脚 */
    #define BSP_UART1_RX_PORT               GPIOA      /**< UART1 RX端口 */
    #define BSP_UART1_RX_PIN                GPIO_PIN_10/**< UART1 RX引脚 */
    #define UART1_RX_BUF_SIZE               256        /**< UART1接收缓冲大小 */
    #define UART1_TX_BUF_SIZE               256        /**< UART1发送缓冲大小 */
    #define UART1_RX_CACHE_BUF_SIZE         64         /**< UART1 DMA接收缓存大小 */
    #define BSP_UART1_IRQ_PRIORITY          0          /**< UART1中断优先级 */
#ifdef BSP_UART1_RX_USING_DMA
    #define BSP_UART1_DMA_RX_INSTANCE       DMA1_Channel5          /**< UART1接收DMA通道 */
    #define BSP_UART1_DMA_RX_IRQn           DMA1_Channel5_IRQn     /**< UART1接收DMA中断号 */
    #define UART1_DMA_RX_IRQHandler         DMA1_Channel5_IRQHandler /**< UART1接收DMA中断入口 */
#endif
#ifdef BSP_UART1_TX_USING_DMA
    #define BSP_UART1_DMA_TX_INSTANCE       DMA1_Channel4          /**< UART1发送DMA通道 */
    #define BSP_UART1_DMA_TX_IRQn           DMA1_Channel4_IRQn     /**< UART1发送DMA中断号 */
    #define UART1_DMA_TX_IRQHandler         DMA1_Channel4_IRQHandler /**< UART1发送DMA中断入口 */
#endif
#endif

/* ============================================================================
 * UART3 配置
 * ============================================================================
 */
#ifdef BSP_USING_UART3
    #define BSP_UART3_TX_PORT               GPIOC       /**< UART3 TX端口 */
    #define BSP_UART3_TX_PIN                GPIO_PIN_10 /**< UART3 TX引脚 */
    #define BSP_UART3_RX_PORT               GPIOC       /**< UART3 RX端口 */
    #define BSP_UART3_RX_PIN                GPIO_PIN_11 /**< UART3 RX引脚 */
    #define UART3_RX_BUF_SIZE               256         /**< UART3接收缓冲大小 */
    #define UART3_TX_BUF_SIZE               256         /**< UART3发送缓冲大小 */
    #define UART3_RX_CACHE_BUF_SIZE         64          /**< UART3接收缓存大小 */
    #define BSP_UART3_IRQ_PRIORITY          0           /**< UART3中断优先级 */
#endif

/* ============================================================================
 * UART5 配置
 * ============================================================================
 */
#ifdef BSP_USING_UART5
    #define BSP_UART5_TX_PORT               GPIOC       /**< UART5 TX端口 */
    #define BSP_UART5_TX_PIN                GPIO_PIN_12 /**< UART5 TX引脚 */
    #define BSP_UART5_RX_PORT               GPIOD       /**< UART5 RX端口 */
    #define BSP_UART5_RX_PIN                GPIO_PIN_2  /**< UART5 RX引脚 */
    #define UART5_RX_BUF_SIZE               1024        /**< UART5接收缓冲大小 */
    #define UART5_TX_BUF_SIZE               1024        /**< UART5发送缓冲大小 */
    #define UART5_RX_CACHE_BUF_SIZE         64          /**< UART5接收缓存大小 */
    #define BSP_UART5_IRQ_PRIORITY          0           /**< UART5中断优先级 */
#endif

/* ============================================================================
 * SPI使能配置
 * ============================================================================
 */
#define BSP_USING_SPI1                  /**< 使能SPI1 */

/* ============================================================================
 * SPI1 配置
 * ============================================================================
 */
#ifdef BSP_USING_SPI1
    #define BSP_SPI1_SCK_PORT              GPIOA         /**< SPI1 SCK端口 */
    #define BSP_SPI1_SCK_PIN               LL_GPIO_PIN_5 /**< SPI1 SCK引脚 */
    #define BSP_SPI1_MISO_PORT             GPIOA         /**< SPI1 MISO端口 */
    #define BSP_SPI1_MISO_PIN              LL_GPIO_PIN_6 /**< SPI1 MISO引脚 */
    #define BSP_SPI1_MOSI_PORT             GPIOA         /**< SPI1 MOSI端口 */
    #define BSP_SPI1_MOSI_PIN              LL_GPIO_PIN_7 /**< SPI1 MOSI引脚 */
    #define BSP_SPI1_CS_PORT               GPIOA         /**< SPI1 CS端口 */
    #define BSP_SPI1_CS_PIN                LL_GPIO_PIN_4 /**< SPI1 CS引脚 */
    #define BSP_SPI1_IRQ_PRIORITY          0             /**< SPI1中断优先级 */
#endif

/* ============================================================================
 * I2C使能配置
 * ============================================================================
 */
#define BSP_USING_I2C1                  /**< 使能I2C1 */
#define BSP_USING_I2C2                  /**< 使能I2C2 */

/* ============================================================================
 * I2C1 配置
 * ============================================================================
 */
#ifdef BSP_USING_I2C1
    #define BSP_I2C1_SCL_PORT              GPIOB      /**< I2C1 SCL端口 */
    #define BSP_I2C1_SCL_PIN               GPIO_PIN_6 /**< I2C1 SCL引脚 */
    #define BSP_I2C1_SDA_PORT              GPIOB      /**< I2C1 SDA端口 */
    #define BSP_I2C1_SDA_PIN               GPIO_PIN_7 /**< I2C1 SDA引脚 */
    #define BSP_I2C1_IRQ_PRIORITY          0          /**< I2C1中断优先级 */
    /* GPIO pin_id for bus recovery (gpio.h: PORTB 16..31, PB6=22, PB7=23) */
    #define BSP_I2C1_SCL_PIN_ID            (22U)
    #define BSP_I2C1_SDA_PIN_ID            (23U)
#endif

/* ============================================================================
 * I2C2 配置
 * ============================================================================
 */
#ifdef BSP_USING_I2C2
    #define BSP_I2C2_SCL_PORT              GPIOB       /**< I2C2 SCL端口 */
    #define BSP_I2C2_SCL_PIN               GPIO_PIN_10 /**< I2C2 SCL引脚 */
    #define BSP_I2C2_SDA_PORT              GPIOB       /**< I2C2 SDA端口 */
    #define BSP_I2C2_SDA_PIN               GPIO_PIN_11 /**< I2C2 SDA引脚 */
    #define BSP_I2C2_IRQ_PRIORITY          0           /**< I2C2中断优先级 */
    /* GPIO pin_id for bus recovery (gpio.h: PORTB 16..31, PB10=26, PB11=27) */
    #define BSP_I2C2_SCL_PIN_ID            (26U)
    #define BSP_I2C2_SDA_PIN_ID            (27U)
#endif

/* Exported typedef ----------------------------------------------------------*/

/* Exported macro ------------------------------------------------------------*/

/* Exported variable prototypes ----------------------------------------------*/

/* Exported function prototypes ----------------------------------------------*/

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __BSP_CONF_H__ */

