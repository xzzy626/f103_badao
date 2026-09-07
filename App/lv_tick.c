#include "lv_tick.h"
#include "stm32f1xx_hal.h"
#include "lvgl.h"

/* LVGL 9 的 tick 源（stm_yz.md 5.7）：
 * 本工程 CubeMX 的 Timebase Source = TIM4（SYS 用 TIM4，SysTick 让给 FreeRTOS），
 * HAL_GetTick() 由 TIM4 中断驱动，1ms 分辨率，恰好满足 LVGL 的毫秒时基。
 * 若以后改成裸机（Timebase = SysTick），HAL_GetTick 写法不变，本文件无需改动。 */

/* 注意：不能叫 lv_tick_get_cb——LVGL 9.5 自己就有同名 API（返回函数指针），会类型冲突。
 * 这里用 app_tick_get_ms 作为我们的 tick 源。 */
uint32_t app_tick_get_ms(void) { return HAL_GetTick(); }

void lv_tick_setup(void)
{
    /* 必须在 lv_init() 之后调用；lv_tick_set_cb 是 9.x 推荐方式，
     * 取代旧的定时器中断里 lv_tick_inc(1) 的写法（二选一）。 */
    lv_tick_set_cb(app_tick_get_ms);
}
