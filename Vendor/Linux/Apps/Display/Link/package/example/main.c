/* 最小 C 示例：演示在纯 C17 工程中调用 libpanel_link.a。
 * 本机无屏幕/按键设备时，panel_start() 返回 -1 属于预期，进程应正常退出。
 */
#include <stdio.h>

#include "panel_link.h"

#ifndef PANEL_EXAMPLE_INPUT
#define PANEL_EXAMPLE_INPUT "sysfs:54,GPIO1_C7"
#endif

int main(void) {
    const panel_config_t cfg = {
        .board = NULL,
        .input = PANEL_EXAMPLE_INPUT,
        .log = NULL,
    };

    if (panel_start(&cfg) != 0) {
        perror("panel_start (no hardware is expected on host)");
    }

    const panel_power_t power = {
        .phase = PANEL_POWER_ON,
        .cause = PANEL_CAUSE_USER,
    };
    panel_set_power(&power);

    const panel_record_t record = {
        .valid = true,
        .cfg = {.on = 0, .type = 1, .interval = 0xff},
        .space_mb = 0.0f,
        .name = "",
    };
    panel_set_record(&record);

    panel_request_t req;
    panel_get_request(&req);
    printf("panel_running=%d req_work_seq=%u\n", panel_running() ? 1 : 0, req.seq[PANEL_REQ_WORK]);

    if (panel_stop() != 0) {
        perror("panel_stop");
        return 1;
    }
    return 0;
}
