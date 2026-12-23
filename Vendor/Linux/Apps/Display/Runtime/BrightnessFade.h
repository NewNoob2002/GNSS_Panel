#pragma once

#include <cstdint>
#include <optional>

namespace display {

/**
 * 面板亮度渐亮状态机，不依赖 LVGL 与 SPI，时间戳由调用方以 uint32_t 毫秒传入并按模运算处理回绕。
 * 时序与曲线对齐 HC32：首帧完成后 300 ms 二次渐亮、16 ms 节流；首帧 1000 ms 未完成时直接写目标值。
 */
class BrightnessFade {
  public:
    static constexpr uint32_t kFadeDurationMs = 300U;
    static constexpr uint32_t kStepIntervalMs = 16U;
    static constexpr uint32_t kFirstFrameTimeoutMs = 1000U;
    static constexpr uint8_t kDefaultTarget = 0xFFU;

    void
    reset() {
        state_ = State::WaitingFirstFrame;
        target_ = kDefaultTarget;
        wait_started_ = false;
        frame_seen_ = false;
        wait_start_ms_ = 0;
        fade_start_ms_ = 0;
        last_step_ms_ = 0;
    }

    /** 记录首个完整帧已完成，下一轮 poll 按 16 ms 步进开始渐亮。 */
    void
    on_frame_complete(uint32_t now_ms) {
        if (state_ != State::WaitingFirstFrame) {
            return;
        }
        frame_seen_ = true;
        state_ = State::Fading;
        fade_start_ms_ = now_ms;
        last_step_ms_ = now_ms;
    }

    /**
     * 更新目标亮度。返回 true 表示调用方应立即向面板写入 level；
     * 首帧前与息屏中只记录目标值，等待首帧完成或唤醒后再使用。
     */
    bool
    set_target(uint8_t level) {
        target_ = level;
        if (state_ == State::WaitingFirstFrame || state_ == State::Sleeping) {
            return false;
        }
        state_ = State::Done;
        return true;
    }

    void
    sleep() {
        state_ = State::Sleeping;
        wait_started_ = false;
        frame_seen_ = false;
    }

    void
    wake() {
        // 保留目标亮度，等唤醒后的完整帧推送完成再重新渐亮。
        state_ = State::WaitingFirstFrame;
        wait_started_ = false;
        frame_seen_ = false;
    }

    /** 推进状态并返回本轮需要写入面板的亮度值；不需要写入时返回 std::nullopt。 */
    std::optional<uint8_t>
    poll(uint32_t now_ms) {
        if (state_ == State::WaitingFirstFrame) {
            // 首次轮询才启动兜底计时，避免应用初始化耗时挤占首帧窗口。
            if (!wait_started_) {
                wait_start_ms_ = now_ms;
                wait_started_ = true;
                return std::nullopt;
            }
            if (static_cast<uint32_t>(now_ms - wait_start_ms_) >= kFirstFrameTimeoutMs) {
                state_ = State::Done;
                return target_;
            }
            return std::nullopt;
        }
        if (state_ != State::Fading) {
            return std::nullopt;
        }
        if (static_cast<uint32_t>(now_ms - last_step_ms_) < kStepIntervalMs) {
            return std::nullopt;
        }
        last_step_ms_ = now_ms;
        const uint32_t elapsed = static_cast<uint32_t>(now_ms - fade_start_ms_);
        if (elapsed >= kFadeDurationMs) {
            state_ = State::Done;
            return target_;
        }
        const uint32_t value = static_cast<uint32_t>(target_) * elapsed * (2U * kFadeDurationMs - elapsed)
                               / (kFadeDurationMs * kFadeDurationMs);
        return static_cast<uint8_t>(value);
    }

    /** 退出前若画面已出现且渐亮尚未完成（且未息屏），须补写目标亮度以保留正常末帧。 */
    bool
    needs_close_flush() const {
        return state_ == State::Fading && frame_seen_;
    }

    uint8_t
    target() const {
        return target_;
    }

  private:
    enum class State : uint8_t {
        WaitingFirstFrame,
        Fading,
        Done,
        Sleeping,
    };

    State state_ = State::WaitingFirstFrame;
    uint8_t target_ = kDefaultTarget;
    bool wait_started_ = false;
    bool frame_seen_ = false;
    uint32_t wait_start_ms_ = 0;
    uint32_t fade_start_ms_ = 0;
    uint32_t last_step_ms_ = 0;
};

} // namespace display
