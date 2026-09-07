#ifndef APP_LV_TICK_H
#define APP_LV_TICK_H
#include <stdint.h>

/* LVGL 9 tick 接线：在 lv_init() 之后调用本函数即可，
 * 之后 LVGL 内部所有时间源自动来自 HAL_GetTick()。
 * （见 stm_yz.md 5.7：不再用旧的 lv_tick_inc()，9.x 推荐 lv_tick_set_cb） */
void lv_tick_setup(void);

/* LVGL 的毫秒 tick 回调（HAL_GetTick 基于 TIM4，见 3.7 Timebase 说明；
 * 裸机时序下 HAL_GetTick 基于 SysTick，同一写法通用）。
 * 命名不用 lv_tick_get_cb：LVGL 9.5 自带同名 API，会冲突。 */
uint32_t app_tick_get_ms(void);

#endif
