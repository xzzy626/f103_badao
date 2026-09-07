# f103_badao CMake 分工速查表

> 霸道 ZET6 + 外接 SRAM + LVGL 9.5.0 + Editor UI。给"CubeMX 重新 Generate 后要做什么"用的速查。
> 四份 CMake：总装(业务) + 三个子工程(芯片底层/图形库/界面)。目标名全局、变量向下——这是能互相 add_subdirectory 打补丁的前提。

## 0. 一句话分层图

```
f103_badao/CMakeLists.txt        ← 总装 + ★业务 USER 段(唯一放心手改的"大"文件)
  ├─ add_subdirectory(cmake/stm32cubemx)  芯片底层: HAL + FreeRTOS + FatFs + Core/Src 板级.c → stm32cubemx / STM32_Drivers / FreeRTOS / FatFs
  ├─ add_subdirectory(lvgl)                图形库: LVGL 9.5.0 → target lvgl(逻辑在 env_support/cmake/os_desktop.cmake)
  └─ add_subdirectory(ui)                  界面: Editor UI 导出 C → lib-ui(+lib-ui_user)(读 ui/user_config.cmake)
最终: f103_badao 链  app_hal(App/) → lib-ui → lvgl → 固件骨架(cmake/stm32cubemx)
```

## 1. 四份文件职责

| 文件 | 谁生成/归属 | 能不能手改 | 作用 | 关键 target/产物 |
|---|---|---|---|---|
| `CMakeLists.txt`(根) | CubeMX **只生成一次**,之后不覆盖 | ✅ 可改(我们业务都在末尾 USER 段) | 总装:建 exe `f103_badao`;把 lvgl/ui/app_hal 拧进来;POST_BUILD 出 hex/bin | exe `f103_badao` → `f103_badao.elf/.hex/.bin` |
| `cmake/stm32cubemx/CMakeLists.txt` | CubeMX **每次 Generate 都重写** | ❌ 别手改 | 收编 HAL/FreeRTOS/FatFs 源码 + Core/Src/startup 应用源;做接口库发头文件/宏 | `stm32cubemx`(INTERFACE)、`STM32_Drivers/FreeRTOS/FatFs`(OBJECT) |
| `lvgl/CMakeLists.txt` + `env_support/cmake/os_desktop.cmake` | LVGL 上游 | ❌ 别手改 | 建 LVGL 核心库;默认去"顶层工程根"找 lv_conf.h;开关带 `CONFIG_` 前缀 | target `lvgl`(=lvgl.a) |
| `ui/CMakeLists.txt` | Editor(Ctrl+B)重新生成 | ❌ 别手改(改 `ui/user_config.cmake`) | 把 UI 源码编成 lib-ui;检测父级 lvgl 自动 PUBLIC 链 | `lib-ui`(生成源)、`lib-ui_user`(手写业务源,OBJECT) |
| `ui/user_config.cmake` | 手动维护的清单 | ✅ 可改 | 声明哪些 .c 是业务源;按 `UI_TARGET_MCU` 二选一后端 | — |

## 2. 怎么跑(Release)

```bash
# 在 f103_badao 下
export PATH="/c/Users/zzy_6/AppData/Local/stm32cube/bundles/gnu-tools-for-stm32/14.3.1+st.2/bin:$PATH"
cmake -S . -B build/term -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/term
# 产物 build/term/f103_badao.bin/.hex/.elf ;大小在末尾由 CMAKE_SIZE 打印
# 期望: RAM≈36KB/64KB(56%,LVGL 堆在外接 SRAM) FLASH≈468KB/512KB(89%)
```

## 3. 顺序与签名铁律(改 CMake 别破)

- **子目录顺序**: `cmake/stm32cubemx` → `lvgl` → `ui`。`ui` 要反查父级已有的 `lvgl`,放错就找不到 target。
- **lv_conf.h 必须放工程根** `f103_badao/lv_conf.h` → LVGL `os_desktop.cmake` 默认去 `CMAKE_SOURCE_DIR` 找。
- **关附属工程开关**(LVGL CMake 默认全 ON,必须覆盖):
  ```cmake
  set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_BUILD_DEMOS    OFF CACHE BOOL "" FORCE)
  set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
  ```
- **UI 后端开关**(放 `add_subdirectory(ui)` 之前):
  ```cmake
  set(UI_TARGET_MCU ON CACHE BOOL "Build UI backend for STM32 MCU")
  ```
- **同一 target 的 `target_link_libraries` 只能用一种签名**: CubeMX 用 plain(`target_link_libraries(名 库…)`),所以 USER 段给 `f103_badao` 加库也全用 plain(144 行那处)。
- **os_shims.c 必须直接 target_sources 进 exe**,不能只靠 app_hal 静态库:ld 按 app_hal→lib-ui→lvgl 顺序扫,osThreadDetach 到 lvgl 才被引用,早错过 app_hal。
- 链接顺序=依赖方在前、被依赖在后:`app_hal lib-ui lvgl`。

## 4. ★CubeMX 重新 Generate 后必查(3 处手改会被覆盖)

1. `Core/Src/fsmc.c` NE3(外接 SRAM): `WriteOperation DISABLE→ENABLE`、`AddressHoldTime 15→0`(照霸道 0/0/8)。
2. `FATFS/Target/ffconf.h`: `_FS_REENTRANT 1→0`(老 R0.11 syscall.c 用 CMSIS v1 API,和 CMSIS-RTOS v2 不匹配→链接错)。
3. LCD 刷屏 DMA2 Ch1 NVIC+IRQHandler:
   - `App/bsp_lcd.c` `lcd_dma_config()` 里的 `HAL_NVIC_SetPriority/EnableIRQ(DMA2_Channel1_IRQn)`(App 代码,不丢);
   - `Core/Src/stm32f1xx_it.c` `USER CODE 1` 区的 `DMA2_Channel1_IRQHandler`(USER 区不覆盖;若日后在 .ioc 勾了该中断要删掉防重定义)。
   - 另注意 `App/` 本身不在 CubeMX 范围,拷过去后 `bsp_lcd.c` 的 FSMC 地址 `0x6C000000/0x6D000000` 也不会被 Generate 动。

## 5. 加东西往哪放

| 想加什么 | 去哪 |
|---|---|
| 新 UI 控件/屏(改设计) | LVGL Editor 真源改 XML→Ctrl+B→`diff -rq` 同步回 `f103_badao/ui`(不动 *_gen.c) |
| 新业务控制 `*_ctrl.c`(手写) | `ui/user_config.cmake` 的清单 + `ui.c` 的 `ui_init()` 注册 |
| 新 App 底层文件(`bsp_*.c` 等) | `f103_badao/App/` 放进去即可(根 CMake `file(GLOB CONFIGURE_DEPENDS)` 自动收) |
| 新 lv_conf 功能开关 | `f103_badao/lv_conf.h`(根,LVGL 自动读) |
| 换屏控制器 | `App/bsp_lcd.h` 里 `LCD_USE_ST7789 ↔ LCD_USE_ILI9341` |

## 6. 仓库/目录提醒

- `f103_badao` git 只跟踪 CubeMX 基线 + App/lv_conf/CMake 等;**不跟踪** `ui/`、`lvgl/`、`Middlewares/`、`.mxproject`、build(见根 .gitignore)。
- `ui/`、`lvgl/` 各自是独立 git 仓库(master),与 `f103_mx` 里那份应保持一致(改完用 `diff -rq` 校验)。
- LVGL 堆在外接 SRAM:`lv_conf.h` `LV_MEM_ADR=0x68000000`、`LV_MEM_SIZE=512KB`;无需改链接脚本,只要 `MX_FSMC_Init`(main 里先于调度器)把 NE3 配好。
