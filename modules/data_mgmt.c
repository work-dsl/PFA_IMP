/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : data_mgmt.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-12-31
 * @brief     : 板卡硬件版本与序列号的 Flash 持久化
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.从 Flash 加载板卡信息，无效时写入缺省值
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "data_mgmt.h"
#include "mtd.h"
#include <string.h>
#include <stdio.h>

#define  LOG_TAG             "data_mgmt"
#define  LOG_LVL             4
#include "log.h"

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/
static board_info_t g_board_info;  /**< 内存中的板卡信息副本 */

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/

/* Exported variables  -------------------------------------------------------*/
extern struct mtd_info bsp_flash_info;

/* Private function prototypes -----------------------------------------------*/
static int board_info_flush(void);

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  从 Flash 加载板卡信息；魔术码无效时写入缺省硬件版本与序列号
 * @param  None
 * @retval None
 */
void data_mgmt_init(void)
{
    size_t retlen;

    // Read the entire board_info structure from flash in one operation.
    mtd_read(&bsp_flash_info, BOARD_INFO_BASE_ADDR, sizeof(g_board_info), &retlen, (uint8_t*)&g_board_info);

    // If the magic number is incorrect or read failed, initialize with default values.
    if ((retlen != sizeof(g_board_info)) || (g_board_info.magic != BOARD_INFO_MAGIC_NUM))
    {
        g_board_info.magic = BOARD_INFO_MAGIC_NUM;
        strncpy(g_board_info.hw_version, HW_VERSION_DEFAULT_STRING, HW_VERSION_BUFSZ - 1);
        g_board_info.hw_version[HW_VERSION_BUFSZ - 1] = '\0'; // Ensure null termination

        strncpy(g_board_info.sn_number, SN_NUMBER_DEFAULT_STRING, SN_NUMBER_BUFSZ - 1);
        g_board_info.sn_number[SN_NUMBER_BUFSZ - 1] = '\0'; // Ensure null termination

        // Write the newly initialized default data to flash.
        if (board_info_flush() != 0) {
            LOG_E("Board info default save failed");
        } else {
            LOG_I("Board info initialized with defaults");
        }
    }
    
    LOG_I("SW=%s HW=%s SN=%s",
          data_mgmt_get_sw_version(),
          data_mgmt_get_hw_version(),
          data_mgmt_get_sn_number());
}

/**
 * @brief  获取编译期软件版本字符串
 * @param  None
 * @retval 软件版本字符串指针
 */
const char* data_mgmt_get_sw_version(void)
{
    return SW_VERSION_STRING;
}

/**
 * @brief  获取当前硬件版本字符串
 * @param  None
 * @retval 硬件版本字符串指针
 */
const char* data_mgmt_get_hw_version(void)
{
    return g_board_info.hw_version;
}

/**
 * @brief  写入硬件版本并刷写 Flash
 * @param  string 硬件版本字符串
 * @param  len 字符串长度
 * @retval 0 成功，非 0 失败
 */
int data_mgmt_set_hw_version(const char *string, uint16_t len)
{
    // Validate input length to prevent buffer overflow.
    if (len >= HW_VERSION_BUFSZ) {
        LOG_W("HW version length invalid: %u", (unsigned)len);
        return -1;
    }

    // Copy the new string into the global struct.
    strncpy(g_board_info.hw_version, string, len);
    g_board_info.hw_version[len] = '\0'; // Ensure null termination

    // Write the entire updated struct to flash.
    return board_info_flush();
}

/**
 * @brief  获取当前序列号字符串
 * @param  None
 * @retval 序列号字符串指针
 */
const char* data_mgmt_get_sn_number(void)
{
    // BUG FIX: Was returning hw_version, now correctly returns sn_number.
    return g_board_info.sn_number;
}

/**
 * @brief  写入序列号并刷写 Flash
 * @param  string 序列号字符串
 * @param  len 字符串长度
 * @retval 0 成功，非 0 失败
 */
int data_mgmt_set_sn_number(const char *string, uint16_t len)
{
    // Validate input length to prevent buffer overflow.
    if (len >= SN_NUMBER_BUFSZ) {
        LOG_W("SN length invalid: %u", (unsigned)len);
        return -1;
    }
    
    // Copy the new string into the global struct.
    strncpy(g_board_info.sn_number, string, len);
    g_board_info.sn_number[len] = '\0'; // Ensure null termination

    // Write the entire updated struct to flash.
    return board_info_flush();
}

/**
 * @brief  Erases and writes the entire g_board_info struct to flash.
 * @param  None
 * @retval 0 on success, non-zero on failure.
 */
static int board_info_flush(void)
{
    struct erase_info info;
    size_t retlen;
    int ret;

    // Set up the erase operation for the entire info block.
    info.addr = BOARD_INFO_BASE_ADDR;
    info.len = sizeof(g_board_info);
    
    // Erase the relevant flash sector(s).
    ret = mtd_erase(&bsp_flash_info, &info);
    if (ret != 0) {
        LOG_E("Board info erase failed: %d", ret);
        return ret;
    }

    ret = mtd_write(&bsp_flash_info, BOARD_INFO_BASE_ADDR, sizeof(g_board_info), &retlen, (uint8_t*)&g_board_info);
    
    if (ret != 0 || retlen != sizeof(g_board_info)) {
        LOG_E("Board info write failed: %d", ret);
        return -1;
    }
    
    return 0;
}
