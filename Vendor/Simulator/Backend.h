#pragma once
#include <SDL.h>
#include <cstdint>

class App;

/**
 * 模拟器业务后端：CMake 按 SIM_BACKEND 只编译其中一个实现。
 * - BackendBoard.cpp：HC32 平台层 + 模拟 HAL + 模拟主控
 * - BackendDemo.cpp：Linux 演示后端
 * 均在主线程调用；start() 之前 LVGL 与显示必须已就绪。
 */
namespace backend {
extern const char* const kWindowTitle;

/** 解析命令行；参数无效时打印用法并返回 false。 */
bool parse_args(int argc, char** argv);

/** 创建并启动应用；失败返回 nullptr。实例由后端持有，stop() 之前有效。 */
App* start();

/** 运行一轮业务与 LVGL，返回距下一个 LVGL 定时器到期的毫秒数。 */
uint32_t update();

/** 在 LVGL 对象仍有效时销毁应用。 */
void stop();

/** Power 键电平（Enter / 鼠标中键）；没有虚拟硬件的后端忽略。 */
void set_power_key(bool pressed);

/** 未被通用操作占用的按键，用于注入后端事件。 */
void on_key(SDL_Keycode key);
} // namespace backend
