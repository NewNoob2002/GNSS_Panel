/** @file lv_conf.h RK3506 的 LVGL 配置；与其他平台共用的部分在 lv_conf_common.h。 */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_MEM_SIZE (128U * 1024U)
#define LV_USE_ASSERT 1
/* 断言失败时停住所在线程：默认的空循环会占满一个核，拖慢同进程的业务线程。 */
#define LV_ASSERT_USE_CUSTOM_INCLUDE 1
#define LV_ASSERT_CUSTOM_INCLUDE <unistd.h>
#define LV_ASSERT_HANDLER                                                                                              \
    for (;;) {                                                                                                         \
        pause();                                                                                                       \
    }

/* 日志与屏上监控独立，交给 app log 回调；LVGL INFO 级刷屏，Debug/Release 均只保留 WARN 及以上。 */
#define LV_USE_LOG 1
#define LV_LOG_PRINTF 0
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN

/* 监控仅在调试固件启用，不改变发布版界面。 */
#ifdef __CORE_DEBUG
#define LV_USE_SYSMON 1
#define LV_USE_PERF_MONITOR 1
#else
#define LV_USE_SYSMON 0
#define LV_USE_PERF_MONITOR 0
#endif

#ifdef RK3506_LVGL_DEMO
/* 独立的上游 benchmark：刷新周期可配置，控件取上游默认值。 */
#define LV_DEF_REFR_PERIOD RK3506_LVGL_DEMO_REFRESH_MS
#define LV_USE_DEMO_BENCHMARK 1
#define LV_USE_DEMO_WIDGETS 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_24 1
#define LV_FONT_MONTSERRAT_26 1
#define LV_CONF_UPSTREAM_WIDGETS
#else
#define LV_DEF_REFR_PERIOD 16
#endif

#include "lv_conf_common.h"

#endif
