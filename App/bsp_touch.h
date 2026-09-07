#ifndef BSP_TOUCH_H
#define BSP_TOUCH_H
#include <stdint.h>

/* ---- XPT2046 命令字节：bit7=1, A2A0 选通道, 8/12bit, PD1PD0 供电 ----
 *  读 X 轴(通道5): 0x90   读 Y 轴(通道1): 0xD0  */
#define CMD_READ_X  0x90
#define CMD_READ_Y  0xD0

/* 校准数据存 Flash 最后一页（512KB 的最后 2KB）。
 * F103VE 512KB Flash = 0x08000000~0x0807FFFF，程序一般占不到这里；
 * 若程序快满，往前挪一页（见 5.6.2 注意）。 */
#define CAL_FLASH_ADDR  0x0807F800u   /* Flash 最后一页(512KB 的最后 2KB) */
#define CAL_MAGIC       0xCFA1C001u   /* 魔数：判断是否已存有效校准 */

typedef struct {
    uint32_t magic;     /* = CAL_MAGIC 表示有效 */
    float    a, b, c;   /* Xs = a*Xa + b*Ya + c */
    float    d, e, f;   /* Ys = d*Xa + e*Ya + f */
    uint32_t checksum;  /* 简单校验和，防 Flash 误写 */
} cal_data_t;

extern cal_data_t g_cal;   /* 运行时用到的校准系数 */

/* ---- XPT2046 裸读（不走 LVGL，校准流程也用它） ---- */
uint16_t xpt2046_read(uint8_t cmd);

/* ---- 校准 ---- */
int  cal_load(cal_data_t * c);          /* 返回 1=读到有效校准, 0=没有(需要校准) */
void cal_save(const cal_data_t * c);    /* 擦页+半字编程存入 Flash */
void touch_calibrate(void);             /* 三点仿射校准（需要显示已初始化） */

/* ---- 坐标换算（供 lv_port_indev 的 read 回调使用） ---- */
void bsp_touch_adc_to_screen(uint16_t ax, uint16_t ay, int32_t * out_x, int32_t * out_y);

/* ---- 按下状态查询（T_PEN 低=按下，按模块极性可改） ---- */
int  bsp_touch_is_pressed(void);

#endif
