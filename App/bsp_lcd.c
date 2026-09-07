#include "bsp_lcd.h"
#include "stm32f1xx_hal.h"
#include "dma.h"    /* CubeMX 生成的 hdma_memtomem_dma2_channel1（DMA2 Ch1） */

/* FSMC Bank1 NE4(霸道 ZET6):DC 走 FSMC_A23=PE2(字节地址位差 0x0100_0000)。
 *   命令地址 0x6C00_0000 (DC=0)   数据地址 0x6D00_0000 (DC=1)
 * FSMC 已由 CubeMX 的 MX_FSMC_Init() 初始化好，这里只用内存映射写。
 * (指南者 NE1 0x6000_0000/0x6002_0000 → 霸道 NE4,见 mcu_yz.md 常量速查表) */
#define LCD_CMD_ADDR   (*(volatile uint16_t *)(0x6C000000u))
#define LCD_DATA_ADDR  (*(volatile uint16_t *)(0x6D000000u))

void bsp_lcd_write_cmd(uint16_t cmd)  { LCD_CMD_ADDR  = cmd; }
void bsp_lcd_write_data(uint16_t dat) { LCD_DATA_ADDR = dat; }
void bsp_lcd_write_block(const uint16_t * buf, uint32_t n) { while (n--) LCD_DATA_ADDR = *buf++; }

/* 16 位接口下，0x2A/0x2B 各发 2 个 16-bit 参数(起、止)，再 0x2C 写显存 */
void bsp_lcd_set_window(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2)
{
    bsp_lcd_write_cmd(0x2A); bsp_lcd_write_data(x1); bsp_lcd_write_data(x2);
    bsp_lcd_write_cmd(0x2B); bsp_lcd_write_data(y1); bsp_lcd_write_data(y2);
    bsp_lcd_write_cmd(0x2C);
}

void bsp_lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color)
{
    bsp_lcd_set_window(x1, y1, x2, y2);
    uint32_t n = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);
    while (n--) bsp_lcd_write_data(color);
}

/* ---- 初始化命令表：(命令, 数据[], 数据长度, 发完后延时 ms) ---- */
typedef struct { uint16_t cmd; uint8_t data[16]; uint8_t len; uint16_t delay_ms; } lcd_init_cmd_t;

#if defined(LCD_USE_ILI9341)
static const lcd_init_cmd_t s_init[] = {
    { 0x01, {0},                        0, 120 },  /* 软复位 */
    { 0x11, {0},                        0, 120 },  /* 退出睡眠 */
    { 0x3A, {0x55},                     1, 0   },  /* 像素格式 16bit RGB565 */
    { 0x36, {0x08},                     1, 0   },  /* MADCTL: BGR=1 */
    { 0xC0, {0x23},                     1, 0   },  /* PowerCtrl1 */
    { 0xC1, {0x10},                     1, 0   },  /* PowerCtrl2 */
    { 0xC5, {0x3E, 0x28},               2, 0   },  /* VCOMCtrl1 */
    { 0xC7, {0x86},                     1, 0   },  /* VCOMCtrl2 */
    { 0xB1, {0x00, 0x18},               2, 0   },  /* 帧率 70Hz */
    { 0xB6, {0x08, 0x82, 0x27},         3, 0   },  /* DisplayCtrl5 */
    { 0xF2, {0x00},                     1, 0   },  /* 3Gamma 关 */
    { 0x26, {0x01},                     1, 0   },  /* Gamma 开 */
    { 0xE0, {0x0F,0x31,0x2B,0x0C,0x0E,0x08,0x4E,0xF1,0x37,0x07,0x10,0x03,0x0E,0x09,0x00}, 15, 0 }, /* Gamma+ */
    { 0xE1, {0x00,0x0E,0x14,0x03,0x11,0x07,0x31,0xC1,0x48,0x08,0x0F,0x0C,0x31,0x36,0x0F}, 15, 0 }, /* Gamma- */
    { 0x29, {0},                        0, 0   },  /* 显示开 */
};
#elif defined(LCD_USE_ILI9486)
static const lcd_init_cmd_t s_init[] = {
    { 0x01, {0},                        0, 120 },
    { 0x11, {0},                        0, 120 },
    { 0x3A, {0x55},                     1, 0   },  /* 16bit RGB565 */
    { 0x36, {0x08},                     1, 0   },  /* MADCTL: BGR=1 */
    { 0xC0, {0x0E},                     1, 0   },
    { 0xC1, {0x10},                     1, 0   },
    { 0xC5, {0x41, 0x1C},               2, 0   },
    { 0xB1, {0x00, 0x1B},               2, 0   },
    { 0xB6, {0x02, 0x02, 0x3B},         3, 0   },
    { 0xE0, {0x0F,0x1B,0x18,0x0B,0x0E,0x09,0x47,0x33,0x47,0x38,0x13,0x13,0x29,0x2F}, 14, 0 },
    { 0xE1, {0x00,0x04,0x07,0x04,0x11,0x06,0x38,0x0C,0x38,0x07,0x0C,0x0C,0x16,0x10}, 14, 0 },
    { 0x29, {0},                        0, 0   },
};
#elif defined(LCD_USE_ST7789)
/* ST7789V 240x320 竖屏(野火指南者 3.2)。寄存器序列取自野火 bsp_ili9341_lcd.c 的
 * ST7789V 分支;0x36=0x00 即竖屏默认扫描方向(240 宽 x320 高)。若画面偏色(红蓝互换)
 * 把 0x36 改 0x08(BGR=1)试;上下/左右颠倒再加 MY/MX。 */
static const lcd_init_cmd_t s_init[] = {
    { 0x01, {0},                        0, 120 },  /* 软复位 */
    { 0x11, {0},                        0, 120 },  /* 退出睡眠 */
    { 0xCF, {0x00, 0xC1, 0x30},         3, 0   },  /* Power ctrl B */
    { 0xED, {0x64, 0x03, 0x12, 0x81},   4, 0   },  /* Power on seq */
    { 0xE8, {0x85, 0x10, 0x78},         3, 0   },  /* Driver timing A */
    { 0xCB, {0x39, 0x2C, 0x00, 0x34, 0x02}, 5, 0 },/* Power ctrl A */
    { 0xF7, {0x20},                     1, 0   },  /* Pump ratio */
    { 0xEA, {0x00, 0x00},               2, 0   },  /* Driver timing B */
    { 0xC0, {0x21},                     1, 0   },  /* Power ctrl 1 */
    { 0xC1, {0x11},                     1, 0   },  /* Power ctrl 2 */
    { 0xC5, {0x2D, 0x33},               2, 0   },  /* VCOM 1 */
    { 0x36, {0x00},                     1, 0   },  /* MADCTL: 竖屏默认 */
    { 0x3A, {0x55},                     1, 0   },  /* 像素格式 RGB565 */
    { 0xB1, {0x00, 0x17},               2, 0   },  /* 帧率 */
    { 0xB6, {0x0A, 0xA2},               2, 0   },  /* Display func */
    { 0xF6, {0x01, 0x30},               2, 0   },  /* 接口 ctrl */
    { 0xF2, {0x00},                     1, 0   },  /* 3G 关 */
    { 0x26, {0x01},                     1, 0   },  /* Gamma 开 */
    { 0xE0, {0xD0,0x00,0x02,0x07,0x0B,0x1A,0x31,0x54,0x40,0x29,0x12,0x12,0x12,0x17}, 14, 0 }, /* Gamma+ */
    { 0xE1, {0xD0,0x00,0x02,0x07,0x05,0x25,0x2D,0x44,0x45,0x1C,0x18,0x16,0x1C,0x1D}, 14, 0 }, /* Gamma- */
    { 0x29, {0},                        0, 0   },  /* 显示开 */
};
#else
  #error "请在 bsp_lcd.h 里定义 LCD_USE_ILI9341 / LCD_USE_ILI9486 / LCD_USE_ST7789"
#endif

static void lcd_send_init(void)
{
    for (uint16_t i = 0; i < sizeof(s_init)/sizeof(s_init[0]); i++) {
        bsp_lcd_write_cmd(s_init[i].cmd);
        for (uint8_t j = 0; j < s_init[i].len; j++) bsp_lcd_write_data(s_init[i].data[j]);
        if (s_init[i].delay_ms) HAL_Delay(s_init[i].delay_ms);
    }
}

void bsp_lcd_set_direction(uint8_t dir)
{
    /* BGR=1(0x08) 为基值；横屏叠加 MV(0x20)。
     * 若画面上下颠倒/镜像，再叠加 MY(0x80)/MX(0x40) 试。 */
    uint8_t m = (uint8_t)(0x08 | (dir == LCD_DIR_LANDSCAPE ? 0x20 : 0x00));
    bsp_lcd_write_cmd(0x36); bsp_lcd_write_data(m);
}

/* ---- DMA 加速刷屏（mem2mem：RAM 像素 -> LCD 数据口 0x6D000000）----
 * 用 DMA2 Channel1（SDIO 占 Ch4，Ch1 空闲）。FSMC 无 DMA 请求线、CubeMX 配
 * 不了，这里用代码初始化。配合单缓冲(见 lv_port_disp_init)：LVGL 在 flush 完成
 * 回调前不复用缓冲，故不会与 DMA 抢 FSMC 总线。
 *
 * ★ 与文档的差异说明：CubeMX 工程里已在 DMA 页建了 MEMTOMEM(DMA2 Ch1)
 *   句柄 hdma_memtomem_dma2_channel1，且 stm32f1xx_it.c 的
 *   DMA2_Channel1_IRQHandler 已调用 HAL_DMA_IRQHandler(&hdma_memtomem_dma2_channel1)、
 *   NVIC 已使能(优先级 5)。为避免重复符号/双句柄，这里直接复用该句柄，
 *   只把它改成刷屏需要的方向参数（源递增、目的固定）并挂完成回调。 */
static DMA_HandleTypeDef * s_lcd_dma = &hdma_memtomem_dma2_channel1;
static volatile uint8_t   s_dma_busy;
static lcd_flush_done_cb_t s_flush_cb;
static void * s_flush_ud;

/* DMA 完成中断（经 stm32f1xx_it.c 的 DMA2_Channel1_IRQHandler -> HAL_DMA_IRQHandler 调到这里） */
static void lcd_dma_tc(DMA_HandleTypeDef * hdma)
{
    (void)hdma;
    s_dma_busy = 0;
    lcd_flush_done_cb_t cb = s_flush_cb; void * ud = s_flush_ud;
    s_flush_cb = NULL;
    if (cb) cb(ud);                 /* -> 触发 lv_display_flush_ready */
}

static void lcd_dma_config(void)
{
    /* CubeMX 生成的参数是 PeriphInc=ENABLE/MemInc=DISABLE，与刷屏方向相反：
     * mem2mem 里“内存侧”是源(像素，要递增)，“外设侧”是目的(LCD 数据口，固定)。 */
    HAL_DMA_DeInit(s_lcd_dma);
    s_lcd_dma->Instance                 = DMA2_Channel1;
    s_lcd_dma->Init.Direction           = DMA_MEMORY_TO_MEMORY;
    s_lcd_dma->Init.PeriphInc           = DMA_PINC_DISABLE;   /* 目的(LCD数据口)固定 */
    s_lcd_dma->Init.MemInc              = DMA_MINC_ENABLE;    /* 源(像素)递增 */
    s_lcd_dma->Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    s_lcd_dma->Init.MemDataAlignment    = DMA_MDATAALIGN_HALFWORD;
    s_lcd_dma->Init.Mode                = DMA_NORMAL;         /* mem2mem 不能 circular */
    s_lcd_dma->Init.Priority            = DMA_PRIORITY_HIGH;
    HAL_DMA_Init(s_lcd_dma);
    /* 本工程未开 USE_HAL_DMA_REGISTER_CALLBACKS，直接挂回调函数指针 */
    s_lcd_dma->XferCpltCallback = lcd_dma_tc;
    /* 指南者 CubeMX 在 MX_DMA_Init 里已使能 DMA2_Channel1_IRQn;霸道新 CubeMX 只使能了
     * DMA1_Ch2/3(USART3)与 DMA2_Ch4/5(SDIO),漏了 DMA2_Ch1——这里补上,否则刷屏 DMA
     * 完成中断不触发、lv_display_flush_ready 永不回调、画面不刷新。优先级 5(≥configMAX_SYSCALL)。 */
    HAL_NVIC_SetPriority(DMA2_Channel1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(DMA2_Channel1_IRQn);
}

/* 启动一次 DMA 刷屏；DMA 完成中断里回调 cb(user_data)。n=像素数。 */
void bsp_lcd_flush_dma(uint16_t * src, uint32_t n, lcd_flush_done_cb_t cb, void * user_data)
{
    if (n == 0) { if (cb) cb(user_data); return; }
    s_flush_cb = cb; s_flush_ud = user_data; s_dma_busy = 1;
    if (HAL_DMA_Start_IT(s_lcd_dma, (uint32_t)src, 0x6D000000u, n) != HAL_OK) {
        s_dma_busy = 0;                       /* 启动失败，退回 CPU 搬运 */
        bsp_lcd_write_block(src, n);
        if (cb) cb(user_data);
    }
}

void bsp_lcd_init(void)
{
    /* 硬件复位（LCD_RST 由 CubeMX 配为输出，见 3.3h） */
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_RESET);
    HAL_Delay(20);
    HAL_GPIO_WritePin(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    HAL_Delay(120);

    lcd_send_init();
    lcd_dma_config();   /* 配置刷屏用 mem2mem DMA(DMA2 Ch1) */

    HAL_GPIO_WritePin(LCD_BL_GPIO_Port, LCD_BL_Pin, GPIO_PIN_SET);  /* 开背光 */
    bsp_lcd_fill(0, 0, LCD_HOR_RES - 1, LCD_VER_RES - 1, 0x0000);  /* 清屏 */
}
