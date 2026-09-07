#include "lv_port_disp.h"
#include "bsp_lcd.h"
#include "lvgl.h"

/* ============ LVGL 显示端口（stm_yz.md 5.4） ============
 * flush 契约（见 5.1）：LVGL 渲染好一块区域后调 disp_flush_cb，
 * 驱动必须在像素搬完后调 lv_display_flush_ready()，在此之前
 * 不得复用/修改 px_map。这里用 bsp_lcd_flush_dma 的完成回调
 * （DMA2 Ch1 中断里）触发 flush_ready，CPU 全程不逐像素搬运。 */

/* DMA 搬完（bsp_lcd 的完成回调，运行在中断上下文）：
 * 通知 LVGL：px_map 缓冲可以复用了 */
static void flush_done_cb(void * ud)
{
    lv_display_flush_ready((lv_display_t *)ud);
}

static void disp_flush_cb(lv_display_t * disp, const lv_area_t * area, uint8_t * px_map)
{
    uint32_t n = (uint32_t)(area->x2 - area->x1 + 1) * (area->y2 - area->y1 + 1);

    bsp_lcd_set_window(area->x1, area->y1, area->x2, area->y2);

    /* F103 无 DMA2D，用 DMA2 mem2mem 把像素送到 LCD 数据口(FSMC)。
     * 异步搬运，完成回调 flush_done_cb 里 flush_ready。
     * ★ 启动失败时 bsp_lcd_flush_dma 内部自动退回 CPU 搬运并同步回调，同样安全。 */
    bsp_lcd_flush_dma((uint16_t *)px_map, n, flush_done_cb, disp);
}

void lv_port_disp_init(void)
{
    bsp_lcd_init();   /* 发复位 + 初始化序列 + 开背光 */

    lv_display_t * disp = lv_display_create(LCD_HOR_RES, LCD_VER_RES);

    /* 分块缓冲(单缓冲)：20 行 = LCD_HOR_RES×20×2 字节。
     * ★ 单缓冲配合单 DMA 通道，避免 DMA 与 CPU 抢 FSMC 总线；
     *   有外部 SRAM 可加大到 40~80 行（见 5.4）。 */
    static uint8_t buf1[LCD_HOR_RES * 20 * 2];
    lv_display_set_buffers(disp, buf1, NULL, sizeof(buf1),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, disp_flush_cb);
}
