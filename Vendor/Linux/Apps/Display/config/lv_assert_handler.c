#include "lv_assert_handler.h"

#include <stdlib.h>

/* 独立工具的默认行为；业务内的面板线程在 PanelThread 中处理故障。 */
__attribute__((weak)) void panel_lvgl_assert_failed(void) {
    abort();
}
