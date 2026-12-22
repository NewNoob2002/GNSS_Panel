#ifndef RM690A0_INIT_H
#define RM690A0_INIT_H

#include <stdint.h>

/**
 * 126×294 RM690A0 模组的尺寸、复位时序与初始化命令。
 * 数值来自原 HC32 工程 Adafruit_ST7789.cpp 的 generic_RM690A0（BSD 许可，见 PanelRm690a0.cpp），
 * 该表用 255 表示 500 ms，这里直接写实际毫秒数。改动会同时影响 X1Pro、XBase 与 RK3506。
 */
enum { RM690A0_WIDTH = 126, RM690A0_HEIGHT = 294 };

struct Rm690a0ResetStep {
    uint8_t level;
    uint8_t hold_ms;
};

struct Rm690a0Command {
    uint8_t command;
    uint8_t count; /* 参数个数，0 或 1 */
    uint8_t value;
    uint16_t delay_ms; /* 发送后等待 */
};

/** 复位脚电平与保持时间；原驱动复位两轮，不得合并。 */
#define RM690A0_RESET_STEPS {{1, 100}, {0, 100}, {1, 200}, {1, 50}, {0, 50}, {1, 150}}

/** 初始化命令，initial_brightness 为 0x51 的初值：需要渐亮的产品传 0，其余传 0xFF。 */
#define RM690A0_INIT_COMMANDS(initial_brightness)                                                                      \
    {                                                                                                                  \
        {0x01, 0, 0x00, 150}, /* 软件复位 */                                                                           \
        {0xFE, 1, 0x01, 0},   /* 切到厂商命令页 1 */                                                                   \
        {0x6A, 1, 0x21, 0},                                                                                            \
        {0xFE, 1, 0x00, 0}, /* 回到用户命令页 */                                                                       \
        {0xC4, 1, 0x80, 0},                                                                                            \
        {0x35, 1, 0x00, 0},               /* 开启 TE 输出 */                                                           \
        {0x51, 1, initial_brightness, 0}, /* 亮度 */                                                                   \
        {0x3A, 1, 0x05, 0},               /* RGB565 */                                                                 \
        {0x20, 0, 0x00, 0},               /* 关闭反色 */                                                               \
        {0x11, 0, 0x00, 500},             /* 退出睡眠 */                                                               \
        {0x29, 0, 0x00, 500},             /* 开显示 */                                                                 \
        {0x36, 1, 0x00, 0},               /* 扫描方向不翻转，RGB 顺序 */                                               \
    }

#endif
