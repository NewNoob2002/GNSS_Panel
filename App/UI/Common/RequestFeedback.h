#pragma once
#include "I18n.h"
#include "lvgl.h"

namespace page {
// 确认只表示后端接收请求，不代表物理操作已经完成。
struct RequestFeedback {
    static constexpr uint32_t kTimeoutMs = 15000; // 超过即提示超时；平台请求仍保留，迟到的确认会更新为已接收。
    i18n::TextId text = i18n::TextId::Count;
    uint32_t since = 0;
    void begin() {
        text = i18n::TextId::RequestWaiting;
        since = lv_tick_get();
    }
    void finish(bool accepted, bool pending) {
        text = !accepted ? i18n::TextId::RequestRejected
               : pending ? i18n::TextId::RequestWaiting
                         : i18n::TextId::RequestReceived;
    }
    void poll(bool pending, bool rejected) {
        if (text != i18n::TextId::RequestWaiting && text != i18n::TextId::RequestTimeout)
            return;
        if (!pending) {
            if (!rejected)
                text = i18n::TextId::RequestReceived;
            else if (text == i18n::TextId::RequestWaiting) // 已提示超时的保持超时
                text = i18n::TextId::RequestRejected;
        }
        else if (lv_tick_elaps(since) >= kTimeoutMs)
            text = i18n::TextId::RequestTimeout;
    }
};
} // namespace page
