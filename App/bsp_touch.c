#include "bsp_touch.h"
#include "bsp_lcd.h"          /* LCD_HOR_RES / LCD_VER_RES（校准靶点用） */
#include "stm32f1xx_hal.h"
#include "main.h"             /* XPT_CS/CLK/MOSI/MISO/PEN（野火指南者 bit-bang 引脚） */
#include <string.h>           /* memcpy */

/* ============ XPT2046 裸读（野火指南者 bit-bang，软件模拟 SPI） ============
 * 板上 XPT 那几根脚(PE0/2/3 + PD13 CS + PE4 PEN)不属于任何硬件 SPI，按野火例程
 * 用 GPIO 软仿：XPT_CS 拉低 -> 逐 bit 写 8 位命令(MOSI 置位、CLK 拉高再拉低)
 *   -> 12 个 CLK 低沿采样 XPT_MISO -> 拉高 XPT_CS。 */
static void xpt_delay(void)
{
    volatile uint32_t n = 32;   /* ~µs 级，参照野火 XPT2046_DelayUS */
    while(n--);
}

static void xpt_write_cmd(uint8_t cmd)
{
    HAL_GPIO_WritePin(XPT_MOSI_GPIO_Port, XPT_MOSI_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(XPT_CLK_GPIO_Port,  XPT_CLK_Pin,  GPIO_PIN_RESET);
    for(int i = 0; i < 8; i++) {
        GPIO_PinState b = (cmd & (0x80u >> i)) ? GPIO_PIN_SET : GPIO_PIN_RESET;
        HAL_GPIO_WritePin(XPT_MOSI_GPIO_Port, XPT_MOSI_Pin, b);
        xpt_delay();
        HAL_GPIO_WritePin(XPT_CLK_GPIO_Port, XPT_CLK_Pin, GPIO_PIN_SET);
        xpt_delay();
        HAL_GPIO_WritePin(XPT_CLK_GPIO_Port, XPT_CLK_Pin, GPIO_PIN_RESET);
    }
}

static uint16_t xpt_read_cmd(void)
{
    HAL_GPIO_WritePin(XPT_MOSI_GPIO_Port, XPT_MOSI_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(XPT_CLK_GPIO_Port,  XPT_CLK_Pin,  GPIO_PIN_SET);
    uint16_t buf = 0;
    for(int i = 0; i < 12; i++) {
        HAL_GPIO_WritePin(XPT_CLK_GPIO_Port, XPT_CLK_Pin, GPIO_PIN_RESET);
        if(HAL_GPIO_ReadPin(XPT_MISO_GPIO_Port, XPT_MISO_Pin) == GPIO_PIN_SET)
            buf |= (uint16_t)(0x800u >> i);          /* bit11..bit0 */
        HAL_GPIO_WritePin(XPT_CLK_GPIO_Port, XPT_CLK_Pin, GPIO_PIN_SET);
    }
    return buf;
}

uint16_t xpt2046_read(uint8_t cmd)
{
    HAL_GPIO_WritePin(XPT_CS_GPIO_Port, XPT_CS_Pin, GPIO_PIN_RESET);
    xpt_write_cmd(cmd);
    uint16_t v = xpt_read_cmd();
    HAL_GPIO_WritePin(XPT_CS_GPIO_Port, XPT_CS_Pin, GPIO_PIN_SET);
    return v;                     /* 12 位结果 */
}

/* XPT_PEN 为低 = 有按下（极性见 5.5/5.6） */
int bsp_touch_is_pressed(void)
{
    return HAL_GPIO_ReadPin(XPT_PEN_GPIO_Port, XPT_PEN_Pin) == GPIO_PIN_RESET;
}

/* ============ 校准数据：Flash 存取（F1 半字编程、先擦整页） ============ */

static uint32_t cal_checksum(const cal_data_t * c)
{
    const uint32_t * p = (const uint32_t *)c;
    uint32_t sum = 0;
    for (uint32_t i = 0; i < sizeof(cal_data_t)/4 - 1; i++) sum += p[i]; /* 不含 checksum 自身 */
    return sum;
}

void cal_save(const cal_data_t * c)
{
    cal_data_t tmp = *c;
    tmp.magic = CAL_MAGIC;
    tmp.checksum = cal_checksum(&tmp);

    HAL_FLASH_Unlock();
    FLASH_EraseInitTypeDef er = {0};
    er.TypeErase    = FLASH_TYPEERASE_PAGES;
    er.Banks        = FLASH_BANK_1;
    er.PageAddress  = CAL_FLASH_ADDR;
    er.NbPages      = 1;
    uint32_t err = 0;
    HAL_FLASHEx_Erase(&er, &err);

    /* F1 Flash 以 16 位(半字)为粒度编程 */
    const uint16_t * src = (const uint16_t *)&tmp;
    for (uint32_t i = 0; i < sizeof(cal_data_t)/2; i++) {
        HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD,
                          CAL_FLASH_ADDR + i*2, src[i]);
    }
    HAL_FLASH_Lock();
}

/* 返回 1=读到有效校准, 0=没有(需要校准) */
int cal_load(cal_data_t * c)
{
    memcpy(c, (const void *)CAL_FLASH_ADDR, sizeof(*c));  /* Flash 内存映射，可直接读 */
    if (c->magic != CAL_MAGIC) return 0;
    if (cal_checksum(c) != c->checksum) return 0;          /* 数据损坏 */
    return 1;
}

/* ============ 坐标换算：ADC -> 屏幕像素（仿射系数来自校准） ============ */
void bsp_touch_adc_to_screen(uint16_t ax, uint16_t ay, int32_t * out_x, int32_t * out_y)
{
    if (out_x) *out_x = (int32_t)(g_cal.a * ax + g_cal.b * ay + g_cal.c);
    if (out_y) *out_y = (int32_t)(g_cal.d * ax + g_cal.e * ay + g_cal.f);
}

/* ============ 三点仿射校准（5.6） ============
 * 在创建 LVGL 输入设备之前跑：先用显示驱动画"十字靶心"，
 * 触摸直接轮询 XPT2046（不走 LVGL 的 indev，避免逻辑纠缠）。 */

#if LV_USE_BSP_TOUCH_CALIB   /* 校准 UI 需要 LVGL；未集成 LVGL 前先不编译这部分 */

#include "lvgl.h"

/* 3 个校准靶点的屏幕坐标（不要贴边、不共线） */
static const lv_point_t cal_targets[3] = {
    { LCD_HOR_RES / 10,             LCD_VER_RES / 10             },  /* 左上 */
    { LCD_HOR_RES - LCD_HOR_RES/10, LCD_VER_RES / 10             },  /* 右上 */
    { LCD_HOR_RES / 2,              LCD_VER_RES - LCD_VER_RES/10 },  /* 下中 */
};

/* 画一个十字靶心在 (x,y) */
static void draw_crosshair(lv_obj_t * parent, lv_coord_t x, lv_coord_t y)
{
    static lv_point_precise_t pts_h[2], pts_v[2];   /* ★ 必须 static：LVGL 不拷贝点数组；lv_line 用 precise 点 */
    pts_h[0].x = x-15; pts_h[0].y = y;    pts_h[1].x = x+15; pts_h[1].y = y;
    pts_v[0].x = x;    pts_v[0].y = y-15;  pts_v[1].x = x;    pts_v[1].y = y+15;
    lv_obj_t * lh = lv_line_create(parent); lv_line_set_points(lh, pts_h, 2);
    lv_obj_t * lv = lv_line_create(parent); lv_line_set_points(lv, pts_v, 2);
    lv_obj_set_style_line_color(lh, lv_color_black(), 0);
    lv_obj_set_style_line_color(lv, lv_color_black(), 0);
    lv_obj_set_style_line_width(lh, 2, 0);
    lv_obj_set_style_line_width(lv, 2, 0);
}

/* 等用户按下并采样：取 10 次平均去抖动 */
static void wait_press_sample(uint16_t * adc_x, uint16_t * adc_y)
{
    while (bsp_touch_is_pressed() == 0) {  /* 等按下 */
        lv_timer_handler();   /* 顺便刷新显示 */
        HAL_Delay(5);
    }
    uint32_t sx = 0, sy = 0;
    for (int i = 0; i < 10; i++) { sx += xpt2046_read(CMD_READ_X); sy += xpt2046_read(CMD_READ_Y); HAL_Delay(2); }
    *adc_x = sx / 10;  *adc_y = sy / 10;
    while (bsp_touch_is_pressed() != 0) {  /* 等松开，避免连记 */
        lv_timer_handler(); HAL_Delay(5);
    }
}

/* 克莱姆法则解 3×3 方程，求仿射 6 系数。返回 1=成功，0=三点共线失败 */
static int cal_solve(const lv_point_t scr[3],
                     const uint16_t ax[3], const uint16_t ay[3],
                     cal_data_t * out)
{
    float d = ax[0]*(ay[1]-ay[2]) + ax[1]*(ay[2]-ay[0]) + ax[2]*(ay[0]-ay[1]);
    if (d > -0.5f && d < 0.5f) return 0;   /* 三点共线 */
    out->a = (scr[0].x*(ay[1]-ay[2]) + scr[1].x*(ay[2]-ay[0]) + scr[2].x*(ay[0]-ay[1])) / d;
    out->b = (scr[0].x*(ax[2]-ax[1]) + scr[1].x*(ax[0]-ax[2]) + scr[2].x*(ax[1]-ax[0])) / d;
    out->c = (scr[0].x*(ax[1]*ay[2]-ax[2]*ay[1])
            + scr[1].x*(ax[2]*ay[0]-ax[0]*ay[2])
            + scr[2].x*(ax[0]*ay[1]-ax[1]*ay[0])) / d;
    out->d = (scr[0].y*(ay[1]-ay[2]) + scr[1].y*(ay[2]-ay[0]) + scr[2].y*(ay[0]-ay[1])) / d;
    out->e = (scr[0].y*(ax[2]-ax[1]) + scr[1].y*(ax[0]-ax[2]) + scr[2].y*(ax[1]-ax[0])) / d;
    out->f = (scr[0].y*(ax[1]*ay[2]-ax[2]*ay[1])
            + scr[1].y*(ax[2]*ay[0]-ax[0]*ay[2])
            + scr[2].y*(ax[0]*ay[1]-ax[1]*ay[0])) / d;
    return 1;
}

/* 完整校准：画靶 -> 采集 -> 解算 -> 存 Flash -> 装载到 g_cal */
void touch_calibrate(void)
{
    lv_obj_t * bg = lv_obj_create(lv_screen_active());
    lv_obj_set_size(bg, LCD_HOR_RES, LCD_VER_RES);
    lv_obj_set_style_bg_color(bg, lv_color_white(), 0);
    lv_obj_set_style_border_width(bg, 0, 0);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_SCROLLABLE);

    uint16_t ax[3], ay[3];
    for (int i = 0; i < 3; i++) {
        draw_crosshair(bg, cal_targets[i].x, cal_targets[i].y);
        lv_timer_handler();              /* 把靶心刷到屏上 */
        wait_press_sample(&ax[i], &ay[i]);
    }
    lv_obj_del(bg);

    if (cal_solve(cal_targets, ax, ay, &g_cal)) {
        cal_save(&g_cal);                /* 存进 Flash，下次开机直接用 */
    }
}

#else  /* LVGL 集成前：提供校准解算但无 UI 的兜底（保持可编译） */

static int cal_solve_raw(const int32_t scr_x[3], const int32_t scr_y[3],
                         const uint16_t ax[3], const uint16_t ay[3],
                         cal_data_t * out)
{
    float d = ax[0]*(ay[1]-ay[2]) + ax[1]*(ay[2]-ay[0]) + ax[2]*(ay[0]-ay[1]);
    if (d > -0.5f && d < 0.5f) return 0;
    out->a = (scr_x[0]*(ay[1]-ay[2]) + scr_x[1]*(ay[2]-ay[0]) + scr_x[2]*(ay[0]-ay[1])) / d;
    out->b = (scr_x[0]*(ax[2]-ax[1]) + scr_x[1]*(ax[0]-ax[2]) + scr_x[2]*(ax[1]-ax[0])) / d;
    out->c = (scr_x[0]*(ax[1]*ay[2]-ax[2]*ay[1])
            + scr_x[1]*(ax[2]*ay[0]-ax[0]*ay[2])
            + scr_x[2]*(ax[0]*ay[1]-ax[1]*ay[0])) / d;
    out->d = (scr_y[0]*(ay[1]-ay[2]) + scr_y[1]*(ay[2]-ay[0]) + scr_y[2]*(ay[0]-ay[1])) / d;
    out->e = (scr_y[0]*(ax[2]-ax[1]) + scr_y[1]*(ax[0]-ax[2]) + scr_y[2]*(ax[1]-ax[0])) / d;
    out->f = (scr_y[0]*(ax[1]*ay[2]-ax[2]*ay[1])
            + scr_y[1]*(ax[2]*ay[0]-ax[0]*ay[2])
            + scr_y[2]*(ax[0]*ay[1]-ax[1]*ay[0])) / d;
    return 1;
}

/* 无 LVGL 时的降级版：靶点退化为屏幕三定点，靠串口/手动采样调用。
 * 集成 LVGL 后改用 LV_USE_BSP_TOUCH_CALIB 版本（画十字交互式校准）。 */
void touch_calibrate(void)
{
    /* 占位：LVGL 未集成时不做交互校准，保持 g_cal 为单位系数(直通) */
    g_cal.magic = 0;
    g_cal.a = 1.0f; g_cal.b = 0.0f; g_cal.c = 0.0f;
    g_cal.d = 0.0f; g_cal.e = 1.0f; g_cal.f = 0.0f;
    (void)cal_solve_raw;
}

#endif  /* LV_USE_BSP_TOUCH_CALIB */

/* 全局校准系数：开机先 cal_load()，没有才 touch_calibrate()（见 5.6.4） */
cal_data_t g_cal = { 0, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0 };
