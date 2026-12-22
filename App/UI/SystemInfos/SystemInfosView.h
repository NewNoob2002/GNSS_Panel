#pragma once

#include <array>
#include "SystemInfosModel.h"
#include "lvgl.h"

namespace page {
class SystemInfosView {
  public:
    void create(lv_obj_t* root);
    /** 每次进入选中工作页，并注册六个分类为正反向焦点。 */
    void group_init();
    bool bind(lv_subject_t* subject);
    void leave();
    void apply_language();
    void update(const SystemInfosState& state);

  private:
    enum class Section { Work, Gps, Wifi, Battery, Storage, System, Count };

    void select(Section section, bool animated);
    /** @brief 播放翻页：整张卡片滚动，同时新页标题卡弹性收窄、旧页展开；direction 为 0 时只收窄。 */
    void start_motion(int direction);
    /** @brief 结束或打断动画：直接落位并隐藏旧页。 */
    void finish_motion();
    static void scroll(void* var, int32_t value);
    static void squeeze(void* var, int32_t value);
    void unbind();
    static void on_focus(lv_event_t* event);
    static void on_state(lv_observer_t* observer, lv_subject_t* subject);

    struct Row {
        lv_obj_t* name;
        lv_obj_t* value;
    };

    static constexpr size_t kSections = static_cast<size_t>(Section::Count);
    /** @brief 一页的整张卡片；页码与位置条属于卡片，翻页时一起滚动，不会压住滚动中的图标。 */
    struct Sheet {
        lv_obj_t* card = nullptr;
        lv_obj_t* rail = nullptr;
        lv_obj_t* icon = nullptr;
        lv_obj_t* title = nullptr;
        lv_obj_t* number = nullptr;
        std::array<lv_obj_t*, kSections> segments{};
        std::array<Row, 5> rows{};
    };
    void create_sheet(Sheet& sheet, lv_obj_t* root) const;
    Sheet& sheet() { return sheets_[active_]; }

    std::array<Sheet, 2> sheets_{};
    size_t active_ = 0;
    int direction_ = 0; ///< 正在滚动的方向：1 为下一页（向上），-1 为上一页，0 为没有滚动。
    std::array<lv_obj_t*, kSections> stops_{}; ///< 不可见的焦点对象，每个分类一个；卡片只有两张，不能直接作焦点。
    const lv_font_t* compact_ = nullptr;
    const lv_font_t* large_ = nullptr;
    lv_observer_t* observer_ = nullptr;
    const SystemInfosState* state_ = nullptr;
    Section section_ = Section::Count;
    bool relayout_ = false;
};
} // namespace page
