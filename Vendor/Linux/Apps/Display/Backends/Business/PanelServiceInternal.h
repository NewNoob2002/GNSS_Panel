#pragma once

#include <cstdint>
#include "PanelService.h"

namespace panel::detail {

/** @brief 读取已发布的业务快照；该领域未发布时返回 false 且不修改输出。 */
bool read(hal::PowerState& out);
bool read(hal::BatteryState& out);
bool read(hal::GNSSState& out);
bool read(hal::ClockState& out);
bool read(hal::WorkState& out);
bool read(hal::RecorderState& out);
bool read(hal::WifiState& out);
bool read(hal::BoardState& out);

/** @brief 电源命令路由结果；handled 为 true 时设备直接返回 ok，不再修改演示模型。 */
struct PowerDispatch {
    bool handled = false;
    bool ok = false;
};

/** @brief 通用写命令路由结果；handled 为 true 时设备直接返回 result，不再修改演示模型。 */
struct CommandDispatch {
    bool handled = false;
    int result = DeviceObject::RES_OK;
};

PowerDispatch dispatch_power_on();
PowerDispatch dispatch_power(hal::PowerCommand action);
CommandDispatch dispatch_work(const hal::WorkCommand& command);
CommandDispatch dispatch_recorder(const hal::RecorderCommand& command);
CommandDispatch dispatch_wifi(const hal::WifiCommand& command);
CommandDispatch dispatch_brightness(uint8_t percent);

/** @brief Init 查询路由；未注册处理函数时返回 false，由设备回退到演示实现。 */
bool dispatch_init_info(hal::InitInfo& info);
bool dispatch_init_poll(hal::InitPoll& poll);

} // namespace panel::detail
