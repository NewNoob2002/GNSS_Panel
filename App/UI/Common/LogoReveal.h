#ifndef APP_COMMON_LOGO_REVEAL_H
#define APP_COMMON_LOGO_REVEAL_H

#include "lvgl.h"
#include "UI/Resource/LogoParts.h"

namespace app {
/** @brief 解码一张 RAW_ALPHA 行程压缩零件（格式见 Resource/tools/logo_rle.py），output 须有 w*h 字节。
 *  @return 数据恰好填满 w*h 时为 true；损坏数据返回 false，且不会越界写。
 */
bool decode_logo(const lv_image_dsc_t& image, uint8_t* output);

/** @brief UI 线程的静态 Logo 播放器；借用表，拥有容器，单动画驱动全部零件与窄高光。 */
class LogoReveal {
  public:
    LogoReveal() = default;
    ~LogoReveal();
    LogoReveal(const LogoReveal&) = delete;
    LogoReveal& operator=(const LogoReveal&) = delete;
    /** @brief 创建固定位置零件；parent 和资源表必须有效且比本组件存活更久。 */
    void create(lv_obj_t* parent, const logo_parts_t& logo);
    /** @brief 从黑色背景重播；分配动画失败时直接应用静止终态。 */
    void play();
    /** @brief 删除借用 this 的动画，供离页及缓存页停止使用。 */
    void stop();
    /** @brief 停止并删除容器及子对象；重复调用安全，必须早于 parent 删除。 */
    void destroy();
    lv_obj_t* container() const { return container_; }

  private:
    /** @brief 压缩零件一次解码到 LVGL 池，绘制时与未压缩 A8 同速；失败时这些零件不显示，不影响启动。 */
    void decode_parts();
    void release_parts();
    static void tick(void* self, int32_t ms);
    static void draw_highlight(lv_event_t* event);
    void apply(uint32_t ms);
    const logo_parts_t* logo_{};
    logo_effect_t timeline_{};
    lv_obj_t* container_{};
    lv_image_dsc_t* decoded_{}; ///< 单次分配：每零件一个描述符，其后为像素；无压缩零件时为空。
    int32_t wipe_front_ = 0;
    int32_t highlight_x_ = -22;
    bool highlighting_ = false;
};
} // namespace app
#endif
