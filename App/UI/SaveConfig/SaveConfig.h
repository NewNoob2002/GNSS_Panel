#pragma once

#include <memory>
#include "SaveConfigModel.h"
#include "SaveConfigView.h"
#include "PageBase.h"

namespace page {
/** Power-off progress. A user action is committed when the progress ends (cancellable before); a platform
 * shutdown only shows its cause. Leaving for Startup follows the platform's standby report.
 */
class SaveConfig final : public PageBase {
  public:
    void onInstalled() override;
    void onViewLoad() override;
    void onViewWillAppear() override;
    void onViewDidAppear() override;
    void onViewWillDisappear() override;
    void onViewUnload() override;
    void onLanguageChanged() override;
    bool onBackRequest() override;

  private:
    static constexpr uint32_t kReplyPollMs = 100;
    static constexpr uint32_t kRejectedMs = 2000;

    void cancel_timer();
    /** 动作已被平台接受：重启返回首页，关机留在本页等待待机。 */
    void finish(hal::PowerCommand action);
    static void on_timeout(lv_timer_t* timer);
    static void on_reply(lv_timer_t* timer);
    SaveConfigView view_{};
    std::unique_ptr<SaveConfigModel> model_;
    lv_timer_t* timer_ = nullptr;
    bool rejection_shown_ = false; ///< 正在停留显示“被拒绝”，到时返回首页。
};
} // namespace page
