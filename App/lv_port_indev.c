#include "lv_port_indev.h"
#include "bsp_touch.h"
#include "lvgl.h"

/* ============ LVGL 触摸输入端口（stm_yz.md 5.5） ============
 * read 契约（见 5.1）：LVGL 周期性调 touch_read_cb（在 lv_timer_handler
 * 里、任务上下文），回调必须瞬间返回、绝不阻塞死等。没按下就报
 * RELEASED 立刻返回；有按下才读两次 XPT2046（各约 12µs）。
 *
 * g_cal 的 6 个仿射系数来自 5.6 三点校准并存进 Flash，开机 cal_load
 * 自动读入；仿射变换自动处理电阻屏的偏移/缩放/旋转/翻转。 */

/* 把 ADC 原始值用仿射系数换算成屏幕像素（系数来自 5.6 校准）。
 * bsp_touch_adc_to_screen 输出 int32，这里转成 lv_coord_t。 */
static void adc_to_screen(uint16_t ax, uint16_t ay, lv_point_t * out)
{
    int32_t x = 0, y = 0;
    bsp_touch_adc_to_screen(ax, ay, &x, &y);
    out->x = (lv_coord_t)x;
    out->y = (lv_coord_t)y;
}

static void touch_read_cb(lv_indev_t * indev, lv_indev_data_t * data)
{
    (void)indev;
    /* T_PEN 为低 = 有按下（按你模块的极性改，见 bsp_touch_is_pressed） */
    if (bsp_touch_is_pressed()) {
        uint16_t ax = xpt2046_read(CMD_READ_X);
        uint16_t ay = xpt2046_read(CMD_READ_Y);
        /* 用校准系数换算成屏幕坐标（仿射，自动处理旋转/翻转） */
        adc_to_screen(ax, ay, &data->point);
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    /* ★ 别死等：没按下就报 RELEASED 立刻返回（见 5.1 回调契约） */
}

void lv_port_indev_init(void)
{
    lv_indev_t * indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
}
