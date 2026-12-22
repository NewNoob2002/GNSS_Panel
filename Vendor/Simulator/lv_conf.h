/** @file lv_conf.h PC 模拟器的 LVGL 配置；与其他平台共用的部分在 lv_conf_common.h。 */
#ifndef LV_CONF_H
#define LV_CONF_H

/* 64 位主机的指针与对象更大，堆大小不代表固件用量；固件内存由 tests/ 中的 LVGL 池测试检查。 */
#define LV_MEM_SIZE (1024U * 1024U)
#define LV_DEF_REFR_PERIOD 10
#define LV_USE_ASSERT 1

/* LVGL INFO 级刷屏，与板端一致只保留 WARN 及以上。 */
#define LV_USE_LOG 1
#define LV_LOG_PRINTF 0
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_USE_SYSMON 1
#define LV_USE_PERF_MONITOR 1

#include "lv_conf_common.h"

#endif
