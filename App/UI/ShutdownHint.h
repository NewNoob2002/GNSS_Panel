#pragma once
#include "lvgl.h"

namespace page {
/** @brief 屏幕顶层的强制关机提示，随应用销毁。 */
class ShutdownHint {
  public:
    ~ShutdownHint();
    void create(uint16_t hold_ms);
    void apply_language();
    void hide();
    /** @return 本次更新是否首次显示。 */
    bool update(uint32_t elapsed_ms);
    bool available() const { return banner_ != nullptr; }

  private:
    lv_obj_t* banner_ = nullptr;
    lv_obj_t* label_ = nullptr;
    lv_obj_t* fill_ = nullptr;
    uint16_t hold_ms_ = 0;
    int32_t fill_width_ = 0;
};
}
