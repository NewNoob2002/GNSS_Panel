#pragma once
#include "Def/DP_GNSS.h"
#include "Def/DP_Work.h"
#include "I18n.h"
#include "PageStyle.h"

namespace page::style {
/** @brief 定位状态的文案、颜色与质量段数；状态栏与首页共用，保证两处一致。 */
struct PositionLook {
    const char* text;
    lv_color_t color;
    int level; ///< 0..3 对应无解/单点/浮点/固定；-1 表示不适用（基准站、演示数据）。
};
/** @brief 无解/演示=危险浅红，基准站=信息蓝，单点/浮点=进度黄，固定=正常绿。 */
inline PositionLook position_look(hal::FixStatus fix, hal::WorkMode mode, bool simulated) {
    using i18n::TextId;
    if (simulated)
        return {"DEMO", kDangerText, -1};
    if (mode == hal::WorkMode::Base)
        return {i18n::text(TextId::PositionBase), kInfo, -1};
    switch (fix) {
    case hal::FixStatus::Single: return {i18n::text(TextId::PositionSingle), kHighlight, 1};
    case hal::FixStatus::Float: return {i18n::text(TextId::PositionFloat), kHighlight, 2};
    case hal::FixStatus::Fixed: return {i18n::text(TextId::PositionFix), kSuccess, 3};
    default: return {i18n::text(TextId::PositionNone), kDangerText, 0};
    }
}
} // namespace page::style
