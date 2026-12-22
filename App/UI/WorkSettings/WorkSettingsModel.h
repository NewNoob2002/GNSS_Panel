#pragma once

#include "UI/Common/Model.h"
#include "UI/Common/RequestFeedback.h"
#include "Def/DP_Work.h"

namespace page {
/** @brief 页面可编辑的一组工作参数。 */
struct WorkSelection {
    hal::WorkTarget target = hal::WorkTarget::Rover;
    unsigned protocol = 0;
    unsigned channel = 0;
};

/** @brief 工作设置页面显示与交互值。 */
struct WorkSettingsState {
    hal::WorkState work{};
    hal::WorkTarget target = hal::WorkTarget::Rover;
    unsigned protocol = 0;
    unsigned channel = 0;
    i18n::TextId feedback = i18n::TextId::Count;
    WorkSelection baseline{}; ///< 进入页面时的值；请求被接收后更新为已提交的值。
    /** @brief 当前选择与基准不同；网络基站不使用电台参数，不比较协议与信道。 */
    bool unapplied() const {
        return target != baseline.target
               || (target != hal::WorkTarget::Ntrip && (protocol != baseline.protocol || channel != baseline.channel));
    }
};

/** @brief 随页面加载创建、卸载销毁；只订阅 Work，通知 StatusBar。 */
class WorkSettingsModel final : public Model<WorkSettingsState> {
  public:
    WorkSettingsModel() : Model("WorkSettingsModel") {}
    bool init();
    bool set_status_bar(bool visible, DataProc::StatusBarStyle style = {});

    void sync_initial(const hal::WorkState& work);
    void cycle_target();
    void cycle_protocol();
    void cycle_channel();
    void clear_feedback();
    void select_channel_feedback();
    void poll_feedback();

    bool apply();

    int onEvent(EventParam_t* event) override;

  private:
    void apply(const dp::Work::State& value);
    void rebase() { state_.baseline = {state_.target, state_.protocol, state_.channel}; }
    template <class Domain> bool load() {
        typename Domain::State value;
        if (!Domain::subscribe(*this) || Domain::pull(*this, value) != RES_OK)
            return false;
        apply(value);
        return true;
    }
    RequestFeedback feedback_{};
};
} // namespace page
