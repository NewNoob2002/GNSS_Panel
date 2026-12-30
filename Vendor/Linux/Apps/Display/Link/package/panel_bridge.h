#pragma once

/**
 * 业务程序与前面板（panel_link.h）之间的桥接模板。
 *
 * 约定：
 * - 先完成业务 GPIO 初始化（通过 sysfs 导出 GPIO54 电源键），再调用 panel_bridge_start()。
 * - 主循环周期（约 100 ms）调用 panel_bridge_poll()，内部非阻塞，不在回调或持锁期间执行耗时操作。
 * - 进程退出前调用 panel_bridge_stop()。
 */

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 按键来源：当前使用 sysfs 电源键 + GPIO1_C7 功能键；后续内核配置 gpio-keys 后可改为 "/dev/input/eventN" */
#ifndef PANEL_BRIDGE_INPUT
#define PANEL_BRIDGE_INPUT "sysfs:54,GPIO1_C7"
#endif

/** 启动面板线程并上报初始状态；失败返回 -1，业务可继续无面板运行。 */
int panel_bridge_start(void);

/** 由业务主循环周期调用（约 100 ms）：上报状态并处理面板请求。 */
void panel_bridge_poll(void);

/** 面板线程是否仍在运行。 */
bool panel_bridge_running(void);

/** 通知面板退出并等待设备释放。 */
int panel_bridge_stop(void);

#ifdef __cplusplus
}
#endif
