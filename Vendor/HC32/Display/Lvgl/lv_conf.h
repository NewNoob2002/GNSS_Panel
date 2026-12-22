/** @file lv_conf.h HC32 的 LVGL 配置；与其他平台共用的部分在 lv_conf_common.h。 */
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_MEM_SIZE (96U * 1024U)
#define LV_DEF_REFR_PERIOD 16
#define LV_USE_ASSERT 0

/* 监控仅在调试固件启用，不改变发布版界面。 */
#ifdef __CORE_DEBUG
#define LV_USE_LOG 1
#define LV_LOG_PRINTF 0
/* MCU 保持 WARN 下限，避免逐帧 TRACE 占满 RTT 非阻塞缓冲。 */
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_USE_FILE_LINE 0
#define LV_USE_SYSMON 1
#define LV_USE_PERF_MONITOR 1
/* 左下角显示 LV_MEM_SIZE 池的当前占用、峰值与碎片率；与右下角帧率标签不重叠，仅用整数格式化。 */
#define LV_USE_MEM_MONITOR 1
#else
#define LV_USE_LOG 0
#define LV_USE_SYSMON 0
#define LV_USE_PERF_MONITOR 0
#define LV_USE_MEM_MONITOR 0
#endif

#include "lv_conf_common.h"

#endif
