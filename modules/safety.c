/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : safety.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-12-31
 * @brief     : 安全监视：LED 心跳闪烁、独立看门狗喂狗与软件复位
 *                   1.LED 以短亮长灭指示运行
 *                   2.主循环喂狗，失败时记录次数
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 1.实现 LED 心跳、看门狗喂狗与软件复位
 *
 *******************************************************************************
 */
/*------------------------------ include --------------------------------------*/
#include "safety.h"
#include "board.h"
#include "gpio.h"
#include "stimer.h"
#include "wdg.h"
#include "errno-base.h"

#define  LOG_TAG             "safety"
#define  LOG_LVL             4
#include "log.h"
/*------------------------------ Macro definition -----------------------------*/

/*------------------------------ typedef definition ---------------------------*/

/*------------------------------ variables prototypes -------------------------*/
stimer_t led_timer;  /**< LED 心跳闪烁定时器 */

static struct wdg_device* iwdg_dev = NULL;  /**< 独立看门狗设备句柄 */

/*------------------------------ application ----------------------------------*/
/**
 * @brief  LED 心跳闪烁：亮 200 ms、灭 800 ms 交替
 * @param  arg 指向本定时器对象，用于改写下一拍周期
 * @retval None
 */
void led_timer_callback(void* arg)
{
    stimer_t *timer = (stimer_t*)arg;

    if (gpio_read(LED_PIN_ID) == 1) {
        gpio_write(LED_PIN_ID, 0);
        stimer_change_period(timer, 200);
    } else {
        gpio_write(LED_PIN_ID, 1);
        stimer_change_period(timer, 800);
    }
}

/**
 * @brief  初始化 LED 心跳定时器并启动独立看门狗
 * @param  None
 * @retval 0 成功，负值表示看门狗启动失败
 */
int safety_init(void)
{
    int ret = 0;
    
    /* set led gpio mode */
    gpio_set_mode(LED_PIN_ID, PIN_OUTPUT_PP, PIN_PULL_UP);
    gpio_write(LED_PIN_ID, 1);

    stimer_create(&led_timer, 800, STIMER_AUTO_RELOAD, led_timer_callback, (void*)&led_timer);
    stimer_start(&led_timer);

    iwdg_dev = wdg_find("stm32_iwdg");
    if (iwdg_dev == NULL) {
        LOG_E("IWDG device not found");
        return -EIO;
    }
    
    ret = wdg_start(iwdg_dev);
    if (ret != 0) {
        LOG_E("IWDG start failed: %d", ret);
        iwdg_dev = NULL;
    } else {
        LOG_I("IWDG started");
    }
    
    return ret;
}

/**
 * @brief  主循环喂狗；连续失败时节流打印告警
 * @param  None
 * @retval None
 */
void safety_task(void)
{
    static uint32_t feed_fail_count = 0U;

    if (iwdg_dev == NULL) {
        return;
    }

    if (wdg_feed(iwdg_dev) != 0) {
        feed_fail_count++;
        /* 仅首次失败或每第 500 次失败打印，避免刷屏 */
        if ((feed_fail_count == 1U) || ((feed_fail_count % 1000U) == 0U)) {
            LOG_W("safety_task: wdg_feed fail, count=%lu", (unsigned long)feed_fail_count);
        }
    } else {
        feed_fail_count = 0U;  /* 成功则清零，便于下次连续失败时再次打印 */
    }
}

/**
 * @brief  关闭中断、等待 Flash 操作结束后触发软件复位
 * @param  None
 * @retval None
 */
void safety_perform_software_reset(void)
{
    LOG_I("Software reset");
    __disable_irq();

    // 确保 Flash 操作完成
    FLASH_WaitForLastOperation(FLASH_TIMEOUT_VALUE);

    IWDG->KR = 0xAAAA;

    // 触发软件复位
    NVIC_SystemReset();

    // 复位指令发出后，CPU 还需要几个时钟周期才能真正复位
    // 加个死循环防止 CPU 继续往下乱跑
    while(1) {}
}

/******************************* End Of File ************************************/
