#pragma once

#include <cstdint>
#include "Def/HAL_Battery.h"
#include "Def/HAL_Board.h"
#include "Def/HAL_Clock.h"
#include "Def/HAL_GNSS.h"
#include "Def/HAL_Init.h"
#include "Def/HAL_Power.h"
#include "Def/HAL_Recorder.h"
#include "Def/HAL_WiFi.h"
#include "Def/HAL_Work.h"

namespace panel {

/**
 * @brief RK3506 显示应用的进程内业务接入接口。
 *
 * 线程与内存约束：
 * - 全部函数仅限应用线程（LVGL 主线程）同步调用，不加锁、不建线程、不做动态分配。
 * - publish() 按值复制状态，不保存调用方指针；未调用本接口前各领域保持演示行为。
 * - Work/Recorder/WiFi 领域已由业务发布且对应处理函数返回 DeviceObject::RES_OK 时，
 *   读取结果会将 pending 置为 true，直到该领域下一次成功 publish() 后以发布值为准；
 *   若处理函数在回调内同步 publish()，则不再把 pending 置回 true。
 *   周期性发布的业务在操作确认前须自行发布 pending=true，避免覆盖待确认态。
 */

/** @brief 推送各领域业务状态送上屏；校验失败返回 false 且不改变已有数据，成功后该领域改用业务数据。 */
bool publish(const hal::PowerState&);
bool publish(const hal::BatteryState&);
bool publish(const hal::GNSSState&);
bool publish(const hal::ClockState&);
bool publish(const hal::WorkState&);
bool publish(const hal::RecorderState&);
bool publish(const hal::WifiState&);
/** @brief 推送板卡状态；其中 brightness 被忽略，亮度归本地屏幕所有。 */
bool publish(const hal::BoardState&);

/**
 * @brief 屏上用户操作的业务处理函数表。
 *
 * - 命令回调返回 DeviceObject 错误码；RES_OK 只表示已接受，不表示已完成；空指针表示不支持。
 * - context 指针由接口原样回传给回调，调用方须保证在替换处理函数或调用 reset() 之前持续有效。
 * - init_info 与 init_poll 必须同时提供或同时为空。
 */
struct Handlers {
    void* context = nullptr;
    int (*power_on)(void* context) = nullptr;
    int (*power)(void* context, hal::PowerCommand) = nullptr;
    int (*work)(void* context, const hal::WorkCommand&) = nullptr;
    int (*recorder)(void* context, const hal::RecorderCommand&) = nullptr;
    int (*wifi)(void* context, const hal::WifiCommand&) = nullptr;
    void (*init_info)(void* context, hal::InitInfo&) = nullptr;
    void (*init_poll)(void* context, hal::InitPoll&) = nullptr;
};

/** @brief 注册处理函数表；init_info 与 init_poll 不成对时返回 false 且不生效。 */
bool set_handlers(const Handlers&);

/** @brief 清除全部已发布业务数据与处理函数，恢复演示行为；不影响本机亮度输出。 */
void reset();

/**
 * @brief 由屏幕所有者（main）登记本机亮度输出，percent 为 20/40/60/80/100；空指针表示只记录亮度。
 *
 * 与业务处理函数分开登记，业务替换或清除 Handlers 时亮度设置仍然有效。apply 返回 DeviceObject 错误码，
 * 非 RES_OK 时亮度状态不变；context 须在登记被替换前持续有效。
 */
void set_brightness_output(int (*apply)(void* context, uint8_t percent), void* context);

} // namespace panel
