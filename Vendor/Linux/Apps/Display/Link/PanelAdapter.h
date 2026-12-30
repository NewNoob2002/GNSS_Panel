#pragma once
#include <array>
#include <cstdint>

#include "PanelService.h"
#include "panel_link.h"

namespace panel {

/**
 * 在面板线程中连接 panel_link 存储与 PanelService：把业务数据换成页面使用的 hal:: 类型上屏，
 * 把屏上操作写成带 seq 的请求。协议编码与页面选项下标的转换只在这里。
 */
class PanelAdapter {
  public:
    /** 比页面的 15 s 超时提示稍晚，使页面先显示“超时”而不是“被拒绝”。 */
    static constexpr uint32_t kRequestTimeoutMs = 16000;
    /** 自检时等待业务首次上报某一域的时限。 */
    static constexpr uint32_t kInitTimeoutMs = 5000;

    /** 接管全部领域：业务尚未上报的显示为无数据，不再出现演示值。须在 App 初始化之前调用。 */
    void begin(uint64_t now_ms);

    /** 数据有变化、有请求待回复或距上次满 200 ms 时重新发布；每轮主循环调用。 */
    void update(uint64_t now_ms);

    /** 注销处理函数并清除已发布的数据。 */
    void end();

  private:
    enum class Reply { None, Pending, Accepted, Rejected };

    Reply reply(panel_req_t which) const;
    void sync();
    void publish_power();
    void publish_battery();
    void publish_gnss();
    void publish_work();
    void publish_record();
    void publish_wifi();
    void publish_device();
    panel_work_cfg_t effective_work() const;
    panel_record_cfg_t effective_record() const;

    static int on_power_on(void* context);
    static int on_power(void* context, hal::PowerCommand action);
    static int on_work(void* context, const hal::WorkCommand& command);
    static int on_recorder(void* context, const hal::RecorderCommand& command);
    static int on_wifi(void* context, const hal::WifiCommand& command);
    static void on_init_info(void* context, hal::InitInfo& info);
    static void on_init_poll(void* context, hal::InitPoll& poll);

    struct Wait {
        uint32_t seq = 0;
        uint64_t since_ms = 0;
    };

    panel_info_t info_{};
    uint32_t version_ = 0;
    uint64_t now_ms_ = 0;
    uint64_t synced_ms_ = 0;
    bool was_on_ = false;
    std::array<Wait, PANEL_REQ_COUNT> waits_{};
};

} // namespace panel
