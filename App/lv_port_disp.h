#ifndef LV_PORT_DISP_H
#define LV_PORT_DISP_H

/* 初始化 LVGL 显示端口（stm_yz.md 5.4）：
 * 1) bsp_lcd_init()：硬件复位 + LCD 初始化序列 + 开背光
 * 2) lv_display_create() + 分块缓冲 + RGB565 + flush 回调
 * 必须在 lv_init() 和 lv_tick_setup() 之后调用。 */
void lv_port_disp_init(void);

#endif
