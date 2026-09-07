#ifndef LV_PORT_INDEV_H
#define LV_PORT_INDEV_H

/* 初始化 LVGL 触摸输入端口（stm_yz.md 5.5）：
 * 创建 POINTER 类型输入设备，read 回调里轮询 XPT2046 + 用
 * g_cal 仿射系数(5.6 校准)把 ADC 值换算成屏幕坐标。
 * 必须在 lv_init()、lv_port_disp_init()、校准(cal_load/touch_calibrate)
 * 之后调用——g_cal 有值，坐标换算才正确。 */
void lv_port_indev_init(void);

#endif
