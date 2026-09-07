/**
 * App/app_main.c — 开机流程 + LVGL 主任务（stm_yz.md 5.8）
 *
 * 职责划分：
 *   - CubeMX 的 main.c / freertos.c 只负责把硬件和 FreeRTOS 拉起来；
 *   - 本文件建唯一的 LVGLTask（freertos.c 在 MX_FREERTOS_Init 里调 app_tasks_create()），
 *     跑 LVGL 全部初始化 + 主循环；
 *   - WiFi worker 线程由 ui_init() 内部的 task_init() 创建，别再单独建（见 5.8 的 4 点说明）。
 *
 * 接入：Core/Src/freertos.c 的 MX_FREERTOS_Init() USER CODE 里加
 *     extern void app_tasks_create(void);
 *     app_tasks_create();
 */
#include "ui.h"               /* ui_init + 各 screen_* extern + UI_SHOW_MUSIC_ENTRY */
#include "lv_tick.h"          /* lv_tick_setup（5.7：HAL_GetTick <- TIM4） */
#include "lv_port_disp.h"     /* lv_port_disp_init（5.4） */
#include "lv_port_indev.h"    /* lv_port_indev_init（5.5） */
#include "bsp_touch.h"        /* g_cal / cal_load / touch_calibrate（5.6） */
#include "bsp_esp8266.h"      /* bsp_esp8266_init（7.3） */
#include "fatfs.h"            /* f_mount / FR_OK / FATFS（6.1） */
#include "cmsis_os.h"         /* osThreadNew / osThreadAttr_t / osDelay（与 CubeMX 生成码同一头） */
#include "stm32f1xx_hal.h"

void LVGLTask(void * argument);

/* 建 LVGLTask（被 freertos.c 的 MX_FREERTOS_Init 调用）。
 * 注意：worker 线程不在这一建，它在 ui_init() 的 task_init() 里按需创建。 */
void app_tasks_create(void)
{
    static const osThreadAttr_t attr = {
        .name       = "LVGL",
        .stack_size = 4096,               /* 字节；FreeRTOS 堆里分配，见 12.x RAM 预算 */
        .priority   = osPriorityNormal,
    };
    osThreadNew(LVGLTask, NULL, &attr);
}

void LVGLTask(void * argument)
{
    (void)argument;

    /* 1) LVGL 核心 + 时间源 */
    lv_init();
    lv_tick_setup();

    /* 2) 显示驱动：bsp_lcd_init + lv_display_create + flush（FSMC+DMA，见 5.4） */
    lv_port_disp_init();

    /* 3) 触摸：先建临时屏当校准的画布，再建输入设备（见 5.5/5.6） */
    lv_obj_t * boot_scr = lv_obj_create(NULL);
    lv_screen_load(boot_scr);

    if(!cal_load(&g_cal)) {
#if defined(LV_USE_BSP_TOUCH_CALIB) && LV_USE_BSP_TOUCH_CALIB
        /* Flash 里没有有效校准时，跑三点交互校准（屏上会依次出十字靶，点 3 下），
         * 算出的系数存进 Flash，下次开机直接 cal_load 命中。 */
        touch_calibrate();
#else
        /* 交互校准未编译（app_hal 没定义 LV_USE_BSP_TOUCH_CALIB）：g_cal 保持恒等直通，
         * 触摸暂时不准。要校准：在根 CMakeLists 给 app_hal 加
         *   target_compile_definitions(app_hal PRIVATE LV_USE_BSP_TOUCH_CALIB=1) */
#endif
    }
    lv_port_indev_init();                 /* 用 g_cal 换算 ADC -> 屏幕坐标 */

    /* 4) 挂载 SD 卡为 0:/（LVGL 的 A: 指到它，UI 的图片/字体从这读，见 6.1/6.2）。
     *    没插卡也能开机：图片会以占位/缺失显示，不阻塞。 */
    static FATFS fs;
    if(f_mount(&fs, "0:", 1) != FR_OK) {
        /* SD 挂载失败：后续 A:img/... 读不到。开机日志(USART1 retarget 后)可看。 */
    }

    /* 5) UI 初始化：建样式/字体/注册事件回调；内部 task_init() 顺带建 worker 线程 */
    lv_lock();
    ui_init("A:");
    lv_unlock();

    /* 6) 建全部永久屏并载入主菜单。
     *    LV_USE_XML 未定义 → ui_init_gen 里那一段建屏被跳过，必须像 sim/main.c 一样
     *    先 lv_obj_create(NULL) 再各自 _create()，漏建会报 screen is NULL。 */
    lv_lock();
    {
        screen_background   = lv_obj_create(NULL);
        screen_computation  = lv_obj_create(NULL);
        screen_boxgame      = lv_obj_create(NULL);
        screen_hrd          = lv_obj_create(NULL);
        screen_time         = lv_obj_create(NULL);
        screen_snake_game   = lv_obj_create(NULL);
        screen_jpg          = lv_obj_create(NULL);
#if UI_SHOW_MUSIC_ENTRY
        screen_music        = lv_obj_create(NULL);
#endif
        screen_wifi         = lv_obj_create(NULL);
        screen_weather      = lv_obj_create(NULL);
        screen_zombie       = lv_obj_create(NULL);

        screen_background_create();
        screen_computation_create();
        screen_boxgame_create();
        screen_hrd_create();
        screen_time_create();
        screen_snake_game_create();
        screen_jpg_create();
#if UI_SHOW_MUSIC_ENTRY
        screen_music_create();
#endif
        screen_wifi_create();
        screen_weather_create();
        screen_zombie_create();
    }
    lv_screen_load(screen_background);    /* 主菜单为起始屏 */
    lv_obj_del(boot_scr);                 /* 删掉校准用的临时屏 */
    lv_unlock();

    /* 7) ESP8266 初始化：阻塞最坏几秒（模块没插/没回 AT 会逐个超时重试）。
     *    嫌开机卡 UI 的话，可挪到单独的更低优先级任务里做（见 5.8 注释）。 */
    bsp_esp8266_init();

    /* 8) LVGL 主循环 */
    for(;;) {
        lv_lock();
        uint32_t idle = lv_timer_handler();   /* 返回距下次需要刷新的毫秒数 */
        lv_unlock();
        osDelay(idle <= 0 ? 5 : idle);
    }
}
