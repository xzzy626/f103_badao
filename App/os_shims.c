/*
 * App/os_shims.c — 链接期缺失符号的兜底实现。
 * 注意:本文件由根 CMakeLists 直接 target_sources() 进可执行文件,
 *       不能只放 app_hal 静态库(会被链接顺序跳过,见根 CMake 注释)。
 */
#include "cmsis_os2.h"
#include "stm32f1xx_hal.h"
#include <sys/time.h>

/*
 * osThreadDetach:LVGL 的 LV_OS_CMSIS_RTOS2 适配(lv_cmsis_rtos2.c)在
 *   lv_thread_delete 里会调它,但 ST 的 FreeRTOS CMSIS v2 移植(cmsis_os2.c)
 *   只声明、未实现(FreeRTOS 任务默认 detached,无 detach/join 语义)。
 *   我们的线程都用默认属性创建(已是 detached),detach 本就是 no-op,返回 osOK。
 *   若将来 ST 升级真实现了,删掉本函数即可。
 */
osStatus_t osThreadDetach(osThreadId_t thread_id)
{
    (void)thread_id;
    return osOK;
}

extern RTC_HandleTypeDef hrtc;   /* CubeMX 生成,定义在 Core/Src/rtc.c */

/* 公历(年/月/日)到"1970-01-01 起的天数"(Howard Hinnant 算法)。
 * 输入 year 为完整年份(如 2026),month 1~12,day 1~31。 */
static int days_from_civil(int year, int month, int day)
{
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const unsigned yoe = (unsigned)(year - era * 400);        /* [0,399] */
    const unsigned doy = (153u * (month + (month > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)day - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int)doe - 719468;                  /* 到 1970-01-01 */
}

/*
 * _gettimeofday:newlib 的 time() 需要,而 CubeMX 的 syscalls.c 没提供。
 * 这里从工程 RTC 取当前时间(HAL_RTC_GetTime/GetDate)并转成 Unix 秒。
 *
 * 依赖 RTC 已被 MX_RTC_Init 初始化。注意 F1 的 RTC:
 *   - Year 字段是 0~99,代表 2000+Year,转换时 +2000;
 *   - 若 rtc.c 没加"BKP 首启才 SetTime/SetDate"保护,则每次上电都会被打回
 *     2000-01-01 00:00,这里返回的就是"距上次上电的时间"(2000 基准);
 *   - 若 LSE 未起振,RTC 不走,时间会停在初始值。
 */
int _gettimeofday(struct timeval * tv, void * tz)
{
    RTC_TimeTypeDef  tm = {0};
    RTC_DateTypeDef  dt = {0};

    (void)tz;

    if(HAL_RTC_GetTime(&hrtc, &tm, RTC_FORMAT_BIN) != HAL_OK) return -1;
    if(HAL_RTC_GetDate(&hrtc, &dt, RTC_FORMAT_BIN) != HAL_OK) return -1;

    int year  = 2000 + dt.Year;                 /* F1: Year=0..99 => 2000..2099 */
    long days = days_from_civil(year, dt.Month, dt.Date);
    long secs = days * 86400L
              + tm.Hours * 3600L
              + tm.Minutes * 60L
              + tm.Seconds;

    if(tv) { tv->tv_sec = secs; tv->tv_usec = 0; }
    return 0;
}
