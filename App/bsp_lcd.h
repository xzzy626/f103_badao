#ifndef BSP_LCD_H
#define BSP_LCD_H
#include <stdint.h>

/* ====== 按你的屏选一 ====== */
/* #define LCD_USE_ILI9341 */      /* 240×320, 16 位并口 */
/* #define LCD_USE_ILI9486 */      /* 320×480, 16 位并口 */
#define LCD_USE_ST7789             /* 240×320 ST7789V(野火指南者 3.2",16 位并口) */

/* 屏幕可见分辨率（必须与 UI 的 small target(240×320, project.xml) 一致，见 5.4 末尾提示）。
 * 2026-09-03 确认：实际屏 = ILI9341，240×320。旧值 300×600 是误设(ILI9341 GRAM 仅 240×320)。 */
#define LCD_HOR_RES   240
#define LCD_VER_RES   320

#define LCD_DIR_PORTRAIT   0
#define LCD_DIR_LANDSCAPE  1

void bsp_lcd_init(void);
void bsp_lcd_set_direction(uint8_t dir);
void bsp_lcd_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2);
void bsp_lcd_write_cmd(uint16_t cmd);
void bsp_lcd_write_data(uint16_t dat);
void bsp_lcd_write_block(const uint16_t * buf, uint32_t n);  /* 连续写 n 个像素 */
void bsp_lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color);

/* DMA 异步刷屏：搬 n 个像素到 LCD，完成时回调 cb(user_data) */
typedef void (*lcd_flush_done_cb_t)(void * user_data);
void bsp_lcd_flush_dma(uint16_t * src, uint32_t n, lcd_flush_done_cb_t cb, void * user_data);
#endif
