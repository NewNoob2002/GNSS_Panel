#include "SystemLoading.h"
#include "Log.h"
#include "PageManager.h"
#include "UI/PageId.h"
#include "UI/Common/PageUtils.h"
#include "UI/Common/PageStyle.h"
#include "UI/Resource/LogoLayout.h"
#include <memory>

using namespace page;

void SystemLoading::onInstalled() {
    setLoadAnimType(PAGE_ANIM::FADE_THROUGH);
    setLoadAnimTime(300);
    setLoadAnimPath(style::panel_transition_path);
    // 遮罩直接渐变到 Logo 底色，避免先压黑再亮起；FADE_THROUGH 仅本页使用，管理器级颜色不影响其他过渡。
    getManager()->setFadeThroughColor(lv_color_hex(oem_logo_layout.background));
}

void SystemLoading::onViewLoad() {
    model_ = std::make_unique<SystemLoadingModel>();
    if (!model_->init())
        app_fatal("SystemLoading", "Model initialization failed");
    std::array<i18n::TextId, SystemLoadingView::kStepCount> titles;
    for (unsigned step = 0; step < titles.size(); ++step)
        titles[step] = model_->step_info(step).title;
    view_.create(getRoot(), titles);
    style::show_demo(getRoot(), model_->state().simulated);
}

void SystemLoading::onViewWillAppear() {
    model_->set_status_bar(false);
    phase_ = Phase::Logo;
    step_ = 0;
    model_->begin_initialization(); // Report reset failures are logged; startup remains non-blocking.
    view_.prepare_logo();
}

void SystemLoading::onViewDidAppear() {
    view_.show_logo();
    APP_LOG_I("SystemLoading", "window=Logo%s", demo_tag());
    // Logo 动画和完成计时都从页面真正可见后开始，包括主机长帧。
    timer_ = lv_timer_create(on_timeout, SystemLoadingView::kLogoMs, this);
    if (!timer_)
        APP_LOG_E("SystemLoading", "preview timer allocation failed");
}

void SystemLoading::cancel_timer() {
    if (timer_) {
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

void SystemLoading::onViewWillDisappear() {
    cancel_timer();
    view_.destroy(); // Stop child animations even when this page remains cached.
    utils::leave_focus_group();
}

void SystemLoading::onViewUnload() {
    model_.reset();
    cancel_timer();
    view_.destroy();
}

void SystemLoading::onLanguageChanged() {
    view_.apply_language();
}

void SystemLoading::begin_step(unsigned step) {
    step_ = step;
    step_status_ = DataProc::InitializationStatus::Pending;
    step_started_ = lv_tick_get();
    view_.begin_step(step);
    poll_initialization(nullptr); // First poll (elapsed 0) at once: instant checks need no extra tick.
}

void SystemLoading::poll_initialization(lv_timer_t* timer) {
    const uint32_t elapsed = lv_tick_elaps(step_started_);
    if (step_status_ == DataProc::InitializationStatus::Pending) {
        // Non-blocking: the backend reports Pending until its check (or its own timeout) is done.
        step_status_ = model_->poll_step(step_, timer ? elapsed : 0);
        if (step_status_ == DataProc::InitializationStatus::Pending) {
            view_.show_waiting(elapsed);
            return;
        }
        step_finished_ = lv_tick_get();
        // A failed node is presentation/log state, never a gate for the next node.
        view_.finish_step(step_, step_status_ == DataProc::InitializationStatus::Ok);
    }
    if (!timer || elapsed < kMinStepMs || lv_tick_elaps(step_finished_) < kResultMs)
        return;
    if (step_ + 1 < SystemLoadingView::kStepCount) {
        begin_step(step_ + 1);
        return;
    }
    phase_ = Phase::Completion;
    lv_timer_set_period(timer, 200); // Retain the 100% window before the completion summary.
    lv_timer_reset(timer);
}

void SystemLoading::on_timeout(lv_timer_t* timer) {
    auto* self = static_cast<SystemLoading*>(lv_timer_get_user_data(timer));
    if (self->phase_ == Phase::Logo) {
        self->phase_ = Phase::Initialization;
        self->view_.show_initialization();
        APP_LOG_I("SystemLoading", "window=Initialization%s", self->demo_tag());
        self->begin_step(0);
        lv_timer_set_period(timer, kPollMs);
        lv_timer_reset(timer);
        return;
    }
    if (self->phase_ == Phase::Initialization) {
        self->poll_initialization(timer);
        return;
    }
    if (self->phase_ == Phase::Completion) {
        self->phase_ = Phase::Ready;
        self->view_.show_ready();
        APP_LOG_I("SystemLoading", "window=Ready%s status=%s; continuing", self->demo_tag(),
                  self->view_.has_failures() ? "warnings" : "OK");
        lv_timer_set_period(timer, 1000);
        lv_timer_reset(timer);
        return;
    }
    self->timer_ = nullptr;
    lv_timer_delete(timer);
    APP_LOG_I("SystemLoading", "window=Dialplate%s", self->demo_tag());
    if (self->getManager()->replace(page::name(PageId::Dialplate)) != PageManager::RES_TYPE::OK)
        APP_LOG_W("SystemLoading", "preview transition rejected");
}
