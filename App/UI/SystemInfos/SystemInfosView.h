#pragma once

#include <array>
#include "SystemInfosModel.h"
#include "lvgl.h"

namespace page {
class SystemInfosView {
  public:
    void create(lv_obj_t* root);
    /** 每次进入选中工作页，并注册六段位置条为正反向焦点。 */
    void group_init();
    bool bind(lv_subject_t* subject);
    void leave();
    void apply_language();
    void update(const SystemInfosState& state);

  private:
    enum class Section { Work, Gps, Wifi, Battery, Storage, System, Count };

    void select(Section section);
    void unbind();
    static void on_focus(lv_event_t* event);
    static void on_state(lv_observer_t* observer, lv_subject_t* subject);

    struct Row {
        lv_obj_t* name;
        lv_obj_t* value;
    };

    lv_obj_t* icon_ = nullptr;
    lv_obj_t* title_ = nullptr;
    lv_obj_t* number_ = nullptr;
    std::array<lv_obj_t*, static_cast<size_t>(Section::Count)> segments_{};
    std::array<Row, 5> rows_{};
    const lv_font_t* compact_ = nullptr;
    const lv_font_t* large_ = nullptr;
    lv_observer_t* observer_ = nullptr;
    const SystemInfosState* state_ = nullptr;
    Section section_ = Section::Count;
    bool relayout_ = false;
};
} // namespace page
