cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME f103_badao)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)

# =============================================================================
# ★ USER CODE：LVGL + Editor UI + App 适配层（霸道 ZET6 移植,mcu_yz.md 第 4~5 步）
#   由 f103_mx/CMakeLists.txt 的 USER 段复制而来,结构/路径两工程一致。
#   - LVGL 9(9.5.0),关 examples/demos/ThorVG;lv_conf.h 已放工程根。
#   - UI 工程在 ui/(lib-ui),App 适配层在 App/(app_hal)。
#   - LV_MEM_ADR=0x68000000 → LVGL 堆在外接 SRAM(NE3),见 lv_conf.h。
# =============================================================================
# 1) LVGL 9：关掉 examples / demos / ThorVG，省编译时间和 Flash。
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS    OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)

add_subdirectory(lvgl)

# 给 lvgl 补中间件头文件路径（与 CubeMX MX_Include_Dirs 一致），编译 lvgl 的 os/fs 适配用：
#  - LV_OS_FREERTOS → lv_os_freertos.c 要 include FreeRTOS.h / portmacro.h
#  - LV_USE_FS_FATFS=1 → lv_fs_fatfs.c 要 include ff.h(ffconf.h 在 FATFS/Target)
target_include_directories(lvgl PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/Third_Party/FreeRTOS/Source/include
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM3
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/Third_Party/FatFs/src
    ${CMAKE_CURRENT_SOURCE_DIR}/FATFS/Target
    # lv_fs_fatfs.c 的 include 链会经 ffconf.h → main.h → stm32f1xx_hal.h，需 HAL 头目录
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32F1xx_HAL_Driver/Inc/Legacy
    # HAL → stm32f1xx.h → core_cm3.h(CMSIS 器件/内核头)
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Device/ST/STM32F1xx/Include
    ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/CMSIS/Include)

# lv_fs_fatfs.c 会经 CubeMX 的 ffconf.h 牵连进 HAL 头，而 stm32f1xx.h 要求先定义器件宏。
target_compile_definitions(lvgl PRIVATE STM32F103xE USE_HAL_DRIVER)

# LV_OS_CMSIS_RTOS2：消费方(lib-ui/app_hal/exe) include lvgl.h 会进 lv_cmsis_rtos2.h → cmsis_os2.h，
# 把 CMSIS_RTOS_V2 目录 PUBLIC 传给所有链接 lvgl 的 target。
target_include_directories(lvgl PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2)

# 2) Editor UI 工程。ui/CMakeLists.txt 会创建 lib-ui（+lib-ui_user OBJECT），
#    并检测到 lvgl target 后自动 PUBLIC 链接它；此处必须在 add_subdirectory(lvgl) 之后。
#    开 UI_TARGET_MCU → ui/user_config.cmake 编 backend_mcu.c、排除 sim/music 后端。
set(UI_TARGET_MCU ON CACHE BOOL "Build UI backend for STM32 MCU")
add_subdirectory(ui)

# backend_mcu.c 在 ui 的 lib-ui_user 里编译，它 include "bsp_esp8266.h"（位于 App/），
# 把 App 加进 lib-ui_user 的头文件搜索路径。
if(TARGET lib-ui_user)
    target_include_directories(lib-ui_user PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/App)
endif()

# 3) App 适配层（LCD/触摸/ESP8266/tick/lv_port_*/app_main）。
#    链接 stm32cubemx(INTERFACE) 拿 HAL/CMSIS/FreeRTOS 头与宏，链接 lvgl 拿 LVGL 头。
#    include ui/ 目录：app_main.c 要 #include "ui.h"。PUBLIC 让最终固件也继承这些。
file(GLOB APP_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/App/*.c)
add_library(app_hal STATIC ${APP_SRC})
target_include_directories(app_hal PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/App
    ${CMAKE_CURRENT_SOURCE_DIR}/ui)

# 触摸交互校准开关：bsp_touch.c 的 #if LV_USE_BSP_TOUCH_CALIB 交互校准时才决定，放这里。
# 去掉下面这行 = 首次上电不自动校准、触摸用恒等系数(基本不可用)，便于先看显示。
target_compile_definitions(app_hal PRIVATE LV_USE_BSP_TOUCH_CALIB=1)

target_link_libraries(app_hal PUBLIC stm32cubemx lvgl)

# 链接期系统 stub(os_shims.c: osThreadDetach 等)必须直接进可执行文件——
# 若放 app_hal 静态库,链接按 app_hal→lib-ui→lvgl 顺序扫,osThreadDetach 到 lvgl 才被
# 引用,早已错过 app_hal,ld 不会回头抽出来。
target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/App/os_shims.c)

# 4) 把三个零件链到最终固件。链接顺序：依赖方在前、被依赖的库在后。
#    ⚠️ CubeMX 对 f103_mx 用的是 plain 签名(target_link_libraries(名 库...))，
#    同一 target 不允许混用 plain 与带 PRIVATE/PUBLIC 的签名，所以这里也用 plain。
target_link_libraries(${CMAKE_PROJECT_NAME}
    app_hal
    lib-ui
    lvgl)

# 5) 链接后自动打印尺寸并生成 .hex / .bin（CMAKE_SIZE/OBJCOPY 由工具链文件提供）。
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_SIZE}    $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_PROJECT_NAME}.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_PROJECT_NAME}.bin
    COMMENT "Printing size and generating .hex / .bin ...")
