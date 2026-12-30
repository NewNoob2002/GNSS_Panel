#pragma once
#include <functional>

namespace display {
class EventWaiter;
struct Options;
} // namespace display

namespace panel {

class PanelAdapter;

/**
 * 打开设备、运行共享应用，直到 waiter 收到停止通知；返回时设备已释放。
 *
 * adapter 为空时显示演示数据（display_app）。ready 在屏幕与按键打开后调用一次，未调用即返回表示打开失败，
 * 此时 errno 为原因。运行中设备出错返回 false。
 */
bool run_panel(const display::Options& options, display::EventWaiter& waiter, PanelAdapter* adapter,
               const std::function<void()>& ready = {});

} // namespace panel
