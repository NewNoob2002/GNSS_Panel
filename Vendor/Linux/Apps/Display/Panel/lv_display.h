#ifndef PANEL_DISPLAY_H
#define PANEL_DISPLAY_H
#include "lvgl.h"
#include "rm690a0.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 绘制缓冲为整屏的几分之一。全屏缓冲让整屏动画每帧只有一个 SPI 窗口，最大帧耗时最短。 */
#ifndef PANEL_DRAW_DIVISOR
#define PANEL_DRAW_DIVISOR 1
#endif
/* 取偶数个像素，保持 4 字节对齐。 */
#define PANEL_DRAW_PIXELS ((RM_WIDTH * RM_HEIGHT / PANEL_DRAW_DIVISOR + 1) & ~1)

struct panel_display {
    struct Rm690a0* screen;
    lv_display_t* display;
    uint16_t draw_buf[PANEL_DRAW_PIXELS]; /* flush 同步完成，第二个绘制缓冲没有收益 */
    uint16_t tx_buf[PANEL_DRAW_PIXELS];   /* 旋转并交换字节后的总线数据 */
    int error;
    int suspended;       /* 息屏期间为 1：跳过 SPI 写入，仅归还缓冲 */
    int frame_completed; /* 末块 flush 成功完成时置 1，由会话消费 */
};

int lv_display_register(struct panel_display* port, struct Rm690a0* screen);
void lv_display_pattern(void);

#ifdef __cplusplus
}
#endif
#endif
