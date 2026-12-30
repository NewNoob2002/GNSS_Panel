/* 业务为 C 程序：接口头文件须能以 C11 单独包含并链接。 */
#include "panel_link.h"

int
main(void) {
    panel_request_t request;
    const panel_power_t power = {PANEL_POWER_ON, PANEL_CAUSE_USER};
    panel_set_power(&power);
    panel_get_request(&request);
    panel_ack(PANEL_REQ_WORK, 1, 0);
    return request.seq[PANEL_REQ_WORK] == 0 && !panel_running() && panel_stop() == 0 ? 0 : 1;
}
