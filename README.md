# f103_badao — LVGL 9 移植到 STM32F103ZET6(野火霸道)+ 外接 SRAM

把一套 **LVGL Pro Editor** 导出的多屏 UI(计算器 / 时钟 / 天气 / 音乐 / 图库 / WiFi / 贪吃蛇 / 打地鼠 / 僵尸等)
移植到 **野火霸道 STM32F103ZET6** 开发板。LVGL 堆(512 KB)放在板载外接 SRAM 中,绕开片内 64 KB RAM 的限制。

> 状态:代码迁移与 Release 编译已通过(Flash 467 KB / 89%,RAM 36 KB / 56%),**尚未上板真机验证**。

## 硬件配置

| 项目 | 配置 |
|---|---|
| MCU | STM32F103ZET6(LQFP144,512 KB Flash / 64 KB RAM) |
| 系统 | FreeRTOS(CubeMX CMSIS-RTOS v2),HAL 时基 TIM4 |
| 图形库 | LVGL 9.5.0,`LV_COLOR_DEPTH = 16`,OS 适配 `LV_OS_CMSIS_RTOS2` |
| 屏幕 | 野火 3.2" 并口屏 **ST7789V 240×320 竖屏**,FSMC NE4,16 位并口 |
| LCD 控制 | CMD `0x6C000000` / DATA `0x6D000000`(D/C = FSMC_A23 = PE2),CS=PG12,RST=PG11,BL=PG6;刷屏用 DMA2 Ch1 |
| 外接 SRAM | IS62WV51216 1 MB,FSMC NE3 基址 `0x68000000`,LVGL 堆 `LV_MEM_ADR = 0x68000000`、`LV_MEM_SIZE = 512 KB` |
| 触摸 | XPT2046,软件模拟 bit-bang:CLK=PG7 / MOSI=PF11 / MISO=PF6 / CS=PF10 / PEN=PF9 |
| ESP8266 | USART3(PB10/PB11,115200,DMA1 Ch2/3),EN=PG13,RST=PG14 |
| SD 卡 | SDIO 4-bit + FatFs,RTC 使用 LSE |

> 若实际屏幕为 ILI9341,改 `App/bsp_lcd.h` 中的 `LCD_USE_ILI9341`(与 `LCD_USE_ST7789` 二选一)。

## 目录结构

```
f103_badao/
├── App/                 # LVGL 应用层:app_main、bsp_lcd/touch/esp8266、lv_port_disp/indev、lv_tick、os_shims
├── Core/                # CubeMX 生成的 HAL 初始化代码(main.c / freertos.c / fsmc.c …)
├── Drivers/             # ST HAL 库 + CMSIS
├── FATFS/               # FatFs 配置与 Target
├── cmake/               # 工具链文件与 CubeMX 源码清单
├── CMakeLists.txt       # 顶层构建
├── f103_badao.ioc       # CubeMX 工程文件(STM32F103ZET6)
├── lv_conf.h            # LVGL 配置(内存搬外接 SRAM 等)
├── STM32F103XX_FLASH.ld # 链接脚本(FLASH 512K / RAM 64K)
├── lvgl/                # LVGL 9.5.0 源码(独立仓库,本仓库不跟踪)
├── ui/                  # LVGL Pro Editor 导出的 UI 工程(独立仓库,本仓库不跟踪)
└── Middlewares/         # FreeRTOS / FatFs 源码(CubeMX 生成,本仓库不跟踪)
```

## 前置依赖

本仓库**不包含** `lvgl/`、`ui/`、`Middlewares/`(见 `.gitignore`),克隆后需自行补齐:

1. **LVGL v9.5.0** — 放到 `lvgl/`:
   ```bash
   git clone --branch v9.5.0 --depth 1 https://github.com/lvgl/lvgl.git lvgl
   ```
2. **ui/** — 由 LVGL Pro Editor 工程导出(含 `ui.c`、`screens/`、`fonts/`、`images/`、`components/`、`backend/`、`user_config.cmake` 等),放到 `ui/`。
3. **Middlewares/** — 用 STM32CubeMX 打开 `f103_badao.ioc` 执行 Generate,或从原工程拷贝 FreeRTOS/FatFs 中间件到 `Middlewares/`。
4. **素材** — 图库图片(BMP)与部分 UI 资源放在 SD 卡根目录,挂载为 `A:`。

工具链(任意路径,保证 `arm-none-eabi-gcc` 在 PATH):
- `arm-none-eabi-gcc` 14.3.1(ST 官方 GNU Tools for STM32)
- CMake ≥ 3.22、Ninja

## 构建

```bash
# 工具链:例如 STM32CubeCLT 下载的 gnu-tools-for-stm32
export PATH="$LOCALAPPDATA/stm32cube/bundles/gnu-tools-for-stm32/14.3.1+st.2/bin:$PATH"

cmake -S . -B build/term -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build/term
```

产物:`build/term/f103_badao.bin` / `.hex`(可用 ST-Link / 串口 ISP 烧录)。

> 必须用 **Release**(`-O2`/`-Os`)。Debug(`-O0`)体积超过 512 KB Flash,放不下。
> 当前资源占用:Flash ≈ 467 KB(89%),RAM ≈ 36 KB / 64 KB(56%,LVGL 堆已搬到外接 SRAM)。

## 启动流程

```
main.c (HAL_Init / MX_*_Init, 含 MX_FSMC_Init 初始化 NE3 外接 SRAM / osKernelStart)
  └─ freertos.c: MX_FREERTOS_Init → USER CODE 调 app_tasks_create()
       └─ App/app_main.c: LVGLTask
            lv_init → lv_tick → lv_port_disp_init (FSMC + DMA2 Ch1)
            → 触摸:片内/ BKP 无校准数据则 touch_calibrate() 三点校准
            → lv_port_indev_init → f_mount("0:") 挂载 SD → ui_init("A:")
            → 主循环 lv_timer_handler()
```

## CubeMX 重新生成后需复查

以下手改在 CubeMX 重新 Generate 后可能被覆盖:

1. `Core/Src/fsmc.c` 的 NE3(SRAM)时序:`WriteOperation` 必须为 `ENABLE`;`AddressHoldTime` 为 `0`(配合 AddressSetup/Data = 0/0/8)。
2. `FATFS/Target/ffconf.h`:`_FS_REENTRANT` 置 `0`(老版 FatFs R0.11 的 CMSIS v1 信号量 API 与 CMSIS-RTOS v2 不兼容)。
3. LCD 刷屏 DMA2 Ch1:确认 `HAL_NVIC_EnableIRQ(DMA2_Channel1)` 与 `Core/Src/stm32f1xx_it.c` 中 `DMA2_Channel1_IRQHandler` 仍存在(在 USER CODE 区内)。
4. `.gitignore` 里的 `lvgl/`、`ui/`、`Middlewares/` 不随本仓库分发。

## 许可

本工程自写代码(App/、部分配置)归作者所有;`Drivers/`、`lvgl/`、`ui/`、`Middlewares/` 等遵循各自上游许可(ST HAL 按 ST 许可,LVGL 为 MIT)。
