/**
 *******************************************************************************
 * @copyright : Copyright To Hangzhou Dinova EP Technology Co.,Ltd
 * @file      : led_core.c
 * @author    : ZJY
 * @version   : V1.0
 * @date      : 2025-07-15
 * @brief     : LED核心框架实现
 * @attention : None
 *******************************************************************************
 * @history   :
 *       V1.0 : 初始版本。
 *
 *******************************************************************************
 */
/* Includes ------------------------------------------------------------------*/
#include "leds.h"
#include "errno-base.h"
#include "minmax.h"
#include <stdio.h>
#include <string.h>

/* Private typedef -----------------------------------------------------------*/

/* Private define ------------------------------------------------------------*/

/* Private macro -------------------------------------------------------------*/

/* Private variables ---------------------------------------------------------*/
static LIST_HEAD(led_device_list);     /* LED设备链表头 */

#if USING_RTOS
static osMutexId_t led_list_mutex = NULL;
static const osMutexAttr_t led_list_mutex_attr = {
    .name = "led_list_mutex",
    .attr_bits = osMutexRecursive,
};
#endif

/* Exported variables  -------------------------------------------------------*/

/* Private function prototypes -----------------------------------------------*/

/* Exported functions --------------------------------------------------------*/
/**
 * @brief  设置 __led_set_brightness
 * @param  led_cdev
 * @param  value
 * @retval 返回值
 */
static int __led_set_brightness(struct led_classdev *led_cdev, unsigned int value)
{
	if (!led_cdev->brightness_set)
		return -ENOTSUPP;

	led_cdev->brightness_set(led_cdev, value);

	return 0;
}

/**
 * @brief  设置 __led_set_brightness_blocking
 * @param  led_cdev
 * @param  value
 * @retval 返回值
 */
static int __led_set_brightness_blocking(struct led_classdev *led_cdev, unsigned int value)
{
	if (!led_cdev->brightness_set_blocking)
		return -ENOTSUPP;

	return led_cdev->brightness_set_blocking(led_cdev, value);
}

/**
 * @brief  led_timer_function
 * @param  arg
 * @retval None
 */
static void led_timer_function(void *arg)
{
    struct led_classdev *led_cdev = arg;
	unsigned long brightness;
	unsigned long delay;

	if (!led_cdev->blink_delay_on || !led_cdev->blink_delay_off) {
		led_set_brightness_nosleep(led_cdev, LED_OFF);
		clear_bit(LED_BLINK_SW, &led_cdev->work_flags);
		return;
	}

	if (test_and_clear_bit(LED_BLINK_ONESHOT_STOP, &led_cdev->work_flags)) {
		clear_bit(LED_BLINK_SW, &led_cdev->work_flags);
		return;
	}

	brightness = led_get_brightness(led_cdev);
	if (!brightness) {
		/* Time to switch the LED on. */
		if (test_and_clear_bit(LED_BLINK_BRIGHTNESS_CHANGE,
					&led_cdev->work_flags))
			brightness = led_cdev->new_blink_brightness;
		else
			brightness = led_cdev->blink_brightness;
		delay = led_cdev->blink_delay_on;
	} else {
		/* Store the current brightness value to be able
		 * to restore it when the delay_off period is over.
		 */
		led_cdev->blink_brightness = brightness;
		brightness = LED_OFF;
		delay = led_cdev->blink_delay_off;
	}

	led_set_brightness_nosleep(led_cdev, brightness);

	/* Return in next iteration if led is in one-shot mode and we are in
	 * the final blink state so that the led is toggled each delay_on +
	 * delay_off milliseconds in worst case.
	 */
	if (test_bit(LED_BLINK_ONESHOT, &led_cdev->work_flags)) {
		if (test_bit(LED_BLINK_INVERT, &led_cdev->work_flags)) {
			if (brightness)
				set_bit(LED_BLINK_ONESHOT_STOP,
					&led_cdev->work_flags);
		} else {
			if (!brightness)
				set_bit(LED_BLINK_ONESHOT_STOP,
					&led_cdev->work_flags);
		}
	}

//	osTimerStart(&led_cdev->blink_timer, delay);
}

/**
 * @brief  设置 set_brightness_delayed_set_brightness
 * @param  led_cdev
 * @param  value
 * @retval None
 */
static void set_brightness_delayed_set_brightness(struct led_classdev *led_cdev,
                                                unsigned int value)
{
	int ret;

	ret = __led_set_brightness(led_cdev, value);
	if (ret == -ENOTSUPP) {
		ret = __led_set_brightness_blocking(led_cdev, value);
		if (ret == -ENOTSUPP)
			/* No back-end support to set a fixed brightness value */
			return;
	}

	if (ret < 0)
        printf("Setting an LED's brightness failed (%d)\n", ret);
}

/**
 * @brief  设置 set_brightness_delayed
 * @param  led_cdev
 * @retval None
 */
static void set_brightness_delayed(struct led_classdev *led_cdev)
{
	if (test_and_clear_bit(LED_BLINK_DISABLE, &led_cdev->work_flags)) {
		led_stop_software_blink(led_cdev);
		set_bit(LED_SET_BRIGHTNESS_OFF, &led_cdev->work_flags);
	}

	/*
	 * Triggers may call led_set_brightness(LED_OFF),
	 * led_set_brightness(LED_FULL) in quick succession to disable blinking
	 * and turn the LED on. Both actions may have been scheduled to run
	 * before this work item runs once. To make sure this works properly
	 * handle LED_SET_BRIGHTNESS_OFF first.
	 */
	if (test_and_clear_bit(LED_SET_BRIGHTNESS_OFF, &led_cdev->work_flags)) {
		set_brightness_delayed_set_brightness(led_cdev, LED_OFF);
		/*
		 * The consecutives led_set_brightness(LED_OFF),
		 * led_set_brightness(LED_FULL) could have been executed out of
		 * order (LED_FULL first), if the work_flags has been set
		 * between LED_SET_BRIGHTNESS_OFF and LED_SET_BRIGHTNESS of this
		 * work. To avoid ending with the LED turned off, turn the LED
		 * on again.
		 */
		if (led_cdev->delayed_set_value != LED_OFF)
			set_bit(LED_SET_BRIGHTNESS, &led_cdev->work_flags);
	}

	if (test_and_clear_bit(LED_SET_BRIGHTNESS, &led_cdev->work_flags))
		set_brightness_delayed_set_brightness(led_cdev, led_cdev->delayed_set_value);

	if (test_and_clear_bit(LED_SET_BLINK, &led_cdev->work_flags)) {
		unsigned long delay_on = led_cdev->delayed_delay_on;
		unsigned long delay_off = led_cdev->delayed_delay_off;

		led_blink_set(led_cdev, &delay_on, &delay_off);
	}
}

#if USING_RTOS
static void led_worker_thread(void *arg)
{
    struct led_classdev *led_cdev = (struct led_classdev *)arg;

    for (;;) {
        /* 等待信号量，直到有任务需要处理 */
        osSemaphoreAcquire(led_cdev->work_semaphore, osWaitForever);

        /* 处理挂起的任务 */
        set_brightness_delayed(led_cdev);
    }
}
#endif

static void led_set_software_blink(struct led_classdev *led_cdev,
                                   unsigned long delay_on,
                                   unsigned long delay_off)
{
	int current_brightness;

	current_brightness = led_get_brightness(led_cdev);
	if (current_brightness)
		led_cdev->blink_brightness = current_brightness;
	if (!led_cdev->blink_brightness)
		led_cdev->blink_brightness = led_cdev->max_brightness;

	led_cdev->blink_delay_on = delay_on;
	led_cdev->blink_delay_off = delay_off;

	/* never on - just set to off */
	if (!delay_on) {
		led_set_brightness_nosleep(led_cdev, LED_OFF);
		return;
	}

	/* never off - just set to brightness */
	if (!delay_off) {
		led_set_brightness_nosleep(led_cdev, led_cdev->blink_brightness);
		return;
	}

	set_bit(LED_BLINK_SW, &led_cdev->work_flags);
	osTimerStart(&led_cdev->blink_timer, 1);
}

/**
 * @brief  led_blink_setup
 * @param  led_cdev
 * @param  delay_on
 * @param  delay_off
 * @retval None
 */
static void led_blink_setup(struct led_classdev *led_cdev,
                             unsigned long *delay_on,
                             unsigned long *delay_off)
{
	if (!test_bit(LED_BLINK_ONESHOT, &led_cdev->work_flags) &&
	    led_cdev->blink_set &&
	    !led_cdev->blink_set(led_cdev, delay_on, delay_off))
		return;

	/* blink with 1 Hz as default if nothing specified */
	if (!*delay_on && !*delay_off)
		*delay_on = *delay_off = 500;

	led_set_software_blink(led_cdev, *delay_on, *delay_off);
}

/**
 * @brief  初始化 led_init_core
 * @param  led_cdev
 * @retval None
 */
void led_init_core(struct led_classdev *led_cdev)
{
    /* 工作线程的属性 */
    const osThreadAttr_t led_worker_attr = {
        .name = "led_worker",
        .stack_size = 256, /* 根据需要调整栈大小 */
        .priority = (osPriority_t) osPriorityNormal,
    };

    /* 创建二进制信号量，用于唤醒工作线程
     * max_count=1, initial_count=0 
     */
    led_cdev->work_semaphore = osSemaphoreNew(1, 0, NULL);
    if (led_cdev->work_semaphore == NULL) {
        /* 错误处理：无法创建信号量 */
        return;
    }

    /* 创建工作线程 */
    led_cdev->worker_thread = osThreadNew(led_worker_thread, led_cdev, &led_worker_attr);
    if (led_cdev->worker_thread == NULL) {
        /* 错误处理：无法创建工作线程 */
        return;
    }
    
    led_cdev->blink_timer = osTimerNew(led_timer_function, osTimerPeriodic, led_cdev, NULL);
}

/**
 * @brief  set blinking with software fallback
 * @param  led_cdev the LED to start blinking
 * @param  delay_on the time it should be on (in ms)
 * @param  delay_off the time it should ble off (in ms)
 * @retval None
 * @details  This function makes the LED blink, attempting to use the
 * hardware acceleration if possible, but falling back to
 * software blinking if there is no hardware blinking or if
 * the LED refuses the passed values.
 *
 * This function may sleep!
 *
 * Note that if software blinking is active, simply calling
 * led_cdev->brightness_set() will not stop the blinking,
 * use led_set_brightness() instead.
 */
void led_blink_set(struct led_classdev *led_cdev,
                   unsigned long *delay_on,
                   unsigned long *delay_off)
{
    osStatus_t status = osOK;
    
	status = osTimerStop(led_cdev->blink_timer);
    if (status) {
        while(1);
    }

	clear_bit(LED_BLINK_SW, &led_cdev->work_flags);
	clear_bit(LED_BLINK_ONESHOT, &led_cdev->work_flags);
	clear_bit(LED_BLINK_ONESHOT_STOP, &led_cdev->work_flags);

	led_blink_setup(led_cdev, delay_on, delay_off);
}

/**
 * @brief  led_blink_set_oneshot - do a oneshot software blink
 * @param  led_cdev the LED to start blinking
 * @param  delay_on the time it should be on (in ms)
 * @param  delay_off the time it should ble off (in ms)
 * @param  invert true - blink off first, then on, leaving the led on
 * @retval None
 * @details  false - blink on first, then off, leaving the led off
 * @note  This function is guaranteed not to sleep.
 */
void led_blink_set_oneshot(struct led_classdev *led_cdev,
                            unsigned long *delay_on,
                            unsigned long *delay_off,
                            bool invert)
{
	if (test_bit(LED_BLINK_ONESHOT, &led_cdev->work_flags) &&
	     osTimerIsRunning(&led_cdev->blink_timer))
		return;

	set_bit(LED_BLINK_ONESHOT, &led_cdev->work_flags);
	clear_bit(LED_BLINK_ONESHOT_STOP, &led_cdev->work_flags);

	if (invert)
		set_bit(LED_BLINK_INVERT, &led_cdev->work_flags);
	else
		clear_bit(LED_BLINK_INVERT, &led_cdev->work_flags);

	led_blink_setup(led_cdev, delay_on, delay_off);
}

/**
 * @brief  设置 led_blink_set_nosleep
 * @param  led_cdev
 * @param  delay_on
 * @param  delay_off
 * @retval None
 */
void led_blink_set_nosleep(struct led_classdev *led_cdev, unsigned long delay_on,
			   unsigned long delay_off)
{
	/* If necessary delegate to a work queue task. */
	if (led_cdev->blink_set && led_cdev->brightness_set_blocking) {
		led_cdev->delayed_delay_on = delay_on;
		led_cdev->delayed_delay_off = delay_off;
		set_bit(LED_SET_BLINK, &led_cdev->work_flags);
		osSemaphoreRelease(led_cdev->work_semaphore); /* 唤醒工作线程 */
		return;
	}

	led_blink_set(led_cdev, &delay_on, &delay_off);
}

/**
 * @brief  停止 led_stop_software_blink
 * @param  led_cdev
 * @retval None
 */
void led_stop_software_blink(struct led_classdev *led_cdev)
{
	osTimerStop(&led_cdev->blink_timer);
	led_cdev->blink_delay_on = 0;
	led_cdev->blink_delay_off = 0;
	clear_bit(LED_BLINK_SW, &led_cdev->work_flags);
}

/**
 * @brief  set LED brightness
 * @param  led_cdev the LED to set
 * @param  brightness the brightness to set it to
 * @retval None
 * @details  Set an LED's brightness, and, if necessary, cancel the
 * software blink timer that implements blinking when the
 * hardware doesn't. This function is guaranteed not to sleep.
 */
void led_set_brightness(struct led_classdev *led_cdev, unsigned int brightness)
{
	/*
	 * If software blink is active, delay brightness setting
	 * until the next timer tick.
	 */
	if (test_bit(LED_BLINK_SW, &led_cdev->work_flags)) {
		/*
		 * If we need to disable soft blinking delegate this to the
		 * work queue task to avoid problems in case we are called
		 * from hard irq context.
		 */
		if (!brightness) {
			set_bit(LED_BLINK_DISABLE, &led_cdev->work_flags);
			osSemaphoreRelease(led_cdev->work_semaphore); /* 唤醒工作线程 */
		} else {
			set_bit(LED_BLINK_BRIGHTNESS_CHANGE, &led_cdev->work_flags);
			led_cdev->new_blink_brightness = brightness;
		}
		return;
	}

	led_set_brightness_nosleep(led_cdev, brightness);
}

/**
 * @brief  设置 led_set_brightness_nopm
 * @param  led_cdev
 * @param  value
 * @retval None
 */
void led_set_brightness_nopm(struct led_classdev *led_cdev, unsigned int value)
{
	/* Use brightness_set op if available, it is guaranteed not to sleep */
	if (!__led_set_brightness(led_cdev, value))
		return;

	/*
	 * Brightness setting can sleep, delegate it to a work queue task.
	 * value 0 / LED_OFF is special, since it also disables hw-blinking
	 * (sw-blink disable is handled in led_set_brightness()).
	 * To avoid a hw-blink-disable getting lost when a second brightness
	 * change is done immediately afterwards (before the work runs),
	 * it uses a separate work_flag.
	 */
	led_cdev->delayed_set_value = value;
	/* Ensure delayed_set_value is seen before work_flags modification */
	__DMB();

	if (value)
		set_bit(LED_SET_BRIGHTNESS, &led_cdev->work_flags);
	else {
		clear_bit(LED_SET_BRIGHTNESS, &led_cdev->work_flags);
		clear_bit(LED_SET_BLINK, &led_cdev->work_flags);
		set_bit(LED_SET_BRIGHTNESS_OFF, &led_cdev->work_flags);
	}

	osSemaphoreRelease(led_cdev->work_semaphore);
}

/**
 * @brief  设置 led_set_brightness_nosleep
 * @param  led_cdev
 * @param  value
 * @retval None
 */
void led_set_brightness_nosleep(struct led_classdev *led_cdev, unsigned int value)
{
	led_cdev->brightness = min(value, led_cdev->max_brightness);
	led_set_brightness_nopm(led_cdev, led_cdev->brightness);
}

/**
 * @brief  set LED brightness synchronously
 * @param  led_cdev the LED to set
 * @param  value the brightness to set it to
 * @retval 返回值
 * @details  Set an LED's brightness immediately. This function will block
 * the caller for the time required for accessing device registers,
 * and it can sleep.
 *
 * Returns: 0 on success or negative error value on failure
 */
int led_set_brightness_sync(struct led_classdev *led_cdev, unsigned int value)
{
	if (led_cdev->blink_delay_on || led_cdev->blink_delay_off)
		return -EBUSY;

	led_cdev->brightness = min(value, led_cdev->max_brightness);
	return __led_set_brightness_blocking(led_cdev, led_cdev->brightness);
}

/* LED设备注册和管理的统一接口实现 */

/**
 * @brief  注册LED设备到核心框架
 * @param  led_cdev LED类设备指针
 * @retval 成功返回0，失败返回负数错误码
 */
int led_classdev_register(struct led_classdev *led_cdev)
{
    int ret = 0;
    
    if (led_cdev == NULL || led_cdev->name == NULL) {
        return -EINVAL;
    }
    
#if USING_RTOS
    if (led_list_mutex != NULL) {
        if (osMutexAcquire(led_list_mutex, osWaitForever) != osOK) {
            return -EBUSY;
        }
    }
#endif
    
    /* 检查设备是否已存在 */
    if (led_find_by_name(led_cdev->name) != NULL) {
        ret = -EEXIST;
        goto exit;
    }
    
    /* 初始化LED核心 */
    led_init_core(led_cdev);
    
    /* 初始化链表节点并添加到设备列表 */
    list_node_init(&led_cdev->node);
    list_add_tail(&led_cdev->node, &led_device_list);
    
exit:
#if USING_RTOS
    if (led_list_mutex != NULL) {
        osMutexRelease(led_list_mutex);
    }
#endif
    
    return ret;
}

/**
 * @brief  注销LED设备
 * @param  led_cdev LED类设备指针
 * @retval None
 */
void led_classdev_unregister(struct led_classdev *led_cdev)
{
    if (led_cdev == NULL) {
        return;
    }
    
#if USING_RTOS
    if (led_list_mutex != NULL) {
        osMutexAcquire(led_list_mutex, osWaitForever);
    }
#endif
    
    /* 关闭LED */
    led_set_brightness(led_cdev, LED_OFF);
    
    /* 停止软件闪烁 */
    led_stop_software_blink(led_cdev);
    
    /* 从链表中移除 */
    list_del(&led_cdev->node);
    
    /* 清理RTOS资源 */
#if USING_RTOS
    if (led_cdev->work_semaphore != NULL) {
        osSemaphoreDelete(led_cdev->work_semaphore);
        led_cdev->work_semaphore = NULL;
    }
    
    if (led_cdev->worker_thread != NULL) {
        osThreadTerminate(led_cdev->worker_thread);
        led_cdev->worker_thread = NULL;
    }
    
    if (led_cdev->blink_timer != NULL) {
        osTimerDelete(led_cdev->blink_timer);
        led_cdev->blink_timer = NULL;
    }
    
    if (led_list_mutex != NULL) {
        osMutexRelease(led_list_mutex);
    }
#endif
}

/**
 * @brief  通过名称查找LED设备
 * @param  name LED设备名称
 * @retval 成功返回LED设备指针，失败返回NULL
 */
struct led_classdev *led_find_by_name(const char *name)
{
    list_t *node;
    struct led_classdev *led_cdev;
    
    if (name == NULL) {
        return NULL;
    }
    
#if USING_RTOS
    if (led_list_mutex != NULL) {
        if (osMutexAcquire(led_list_mutex, osWaitForever) != osOK) {
            return NULL;
        }
    }
#endif
    
    /* 遍历设备链表查找匹配的设备 */
    list_for_each(node, &led_device_list) {
        led_cdev = list_entry(node, struct led_classdev, node);
        if (led_cdev != NULL && led_cdev->name != NULL &&
            strcmp(led_cdev->name, name) == 0) {
#if USING_RTOS
            if (led_list_mutex != NULL) {
                osMutexRelease(led_list_mutex);
            }
#endif
            return led_cdev;
        }
    }
    
#if USING_RTOS
    if (led_list_mutex != NULL) {
        osMutexRelease(led_list_mutex);
    }
#endif
    
    return NULL;
}

/**
 * @brief  初始化LED子系统
 * @param  None
 * @retval 成功返回0，失败返回负数错误码
 */
int led_subsystem_init(void)
{
#if USING_RTOS
    /* 初始化互斥锁 */
    if (led_list_mutex == NULL) {
        led_list_mutex = osMutexNew(&led_list_mutex_attr);
        if (led_list_mutex == NULL) {
            return -ENOMEM;
        }
    }
#endif
    
    /* LED设备链表已通过LIST_HEAD静态初始化 */
    return 0;
}

/* Private functions ---------------------------------------------------------*/

