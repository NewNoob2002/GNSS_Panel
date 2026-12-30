#include "SystemInfosView.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <tuple>
#include "FixedFormat.h"
#include "I18n.h"
#include "UI/Common/PageStyle.h"
#include "UI/Common/PageUtils.h"
#include "UI/Resource/ResourcePool.h"
#include "lvgl_private.h"

using namespace page;

namespace {
using i18n::TextId;
struct SectionSpec {
    TextId title;
    TextId names;
    const char* image;
    size_t fields;
};
constexpr SectionSpec sections[] = {
    {TextId::SystemWorkTitle, TextId::SystemWorkInfo, "workmode", 5},
    {TextId::SystemGpsTitle, TextId::SystemGpsInfo, "map_location", 3},
    {TextId::SystemWifiTitle, TextId::SystemWifiInfo, "wifi", 3},
    {TextId::SystemBatteryTitle, TextId::SystemBatteryInfo, "battery_info", 4},
    {TextId::SystemStorageTitle, TextId::SystemStorageInfo, "storage", 5},
    {TextId::SystemTitle, TextId::SystemInfo, "system_info", 4},
};

constexpr int rail_x = 8, rail_width = 74;
constexpr int name_x = 91, value_x = 158;
constexpr int value_width = 128;
constexpr int full_width = value_x - name_x + value_width;
constexpr int card_y = 4, card_gap = 2, rail_y = 6;
// 翻页沿用旧版列表的手感：整卡滚动为 LVGL 滚动动画的 400 ms 减速，标题卡在近整屏宽与收窄之间
// 以 200 ms overshoot 曲线变化，先压过头再弹回。
constexpr int rail_wide = 268;
constexpr uint32_t scroll_ms = 400, squeeze_ms = 200;
constexpr int32_t squeeze_range = 1024;

int scroll_distance() {
    return LV_VER_RES - 2 * card_y + card_gap;
}

constexpr size_t field_capacity = 48;
using Field = char[field_capacity];
using Fields = std::array<Field, 5>;

const char* on_off(bool value) {
    return i18n::text(value ? TextId::StatusOn : TextId::StatusOff);
}

void set_text(lv_obj_t* label, const char* text) {
    if (std::strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

lv_point_t measure(const char* text, const lv_font_t* font, int width = LV_COORD_MAX) {
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, width, LV_TEXT_FLAG_NONE);
    return size;
}

void copy_text(char* output, size_t capacity, const char* input) {
    const size_t length = strnlen(input, capacity - 1);
    std::memcpy(output, input, length);
    output[length] = '\0';
}

template <size_t N>
void identifier(Field& field, const std::array<char, N>& input, const char* fallback) {
    static_assert(N < field_capacity);
    const auto end = std::find(input.begin(), input.end(), '\0');
    const bool printable = std::all_of(input.begin(), end, [](char c) { return c >= ' ' && c <= '~'; });
    if (printable && end != input.begin()) {
        const size_t length = static_cast<size_t>(end - input.begin());
        std::memcpy(field, input.data(), length);
        field[length] = '\0';
    } else {
        copy_text(field, sizeof(field), fallback);
    }
}

bool has_ssid_glyphs(const char* name, const lv_font_t* font) {
    for (uint32_t i = 0; name[i];) {
        const auto start = i;
        const auto codepoint = lv_text_encoded_next(name, &i);
        const unsigned encoded_size = codepoint < 0x80 ? 1 : codepoint < 0x800 ? 2 : codepoint < 0x10000 ? 3 : 4;
        lv_font_glyph_dsc_t glyph{};
        if (i - start != encoded_size || codepoint < ' ' || codepoint == 0x7f
            || !lv_font_get_glyph_dsc(font, &glyph, codepoint, 0) || glyph.is_placeholder)
            return false;
    }
    return true;
}

// 从中间缩短到一行，始终沿 UTF-8 码点边界保留两端；SSID 另保留 STA/AP 前缀。
void shorten(Field& field, const lv_font_t* font, uint32_t prefix, int width) {
    if (measure(field, font).x <= width)
        return;

    std::array<uint32_t, field_capacity> offsets{};
    offsets[0] = prefix;
    size_t count = 0;
    for (uint32_t i = prefix; field[i];) {
        lv_text_encoded_next(field, &i);
        offsets[++count] = i;
    }
    char shortened[field_capacity];
    for (size_t removed = 1; removed + 1 < count; ++removed) {
        const size_t keep = count - removed;
        const auto head = offsets[(keep + 1) / 2];
        const auto tail = offsets[count - keep / 2];
        std::snprintf(shortened, sizeof(shortened), "%.*s...%s", static_cast<int>(head), field, field + tail);
        if (measure(shortened, font).x <= width) {
            copy_text(field, sizeof(field), shortened);
            return;
        }
    }
}

template <typename... Texts>
void copy_values(Fields& fields, Texts... texts) {
    size_t i = 0;
    (copy_text(fields[i++], field_capacity, texts), ...);
}

void format_ip(Field& field, const std::array<uint8_t, 4>& ip) {
    std::snprintf(field, field_capacity, "%u.%u.%u.%u", static_cast<unsigned>(ip[0]), static_cast<unsigned>(ip[1]),
                  static_cast<unsigned>(ip[2]), static_cast<unsigned>(ip[3]));
}

void work_values(Fields& fields, const hal::WorkState& work, const lv_font_t* font, const char* na) {
    if (!work.valid)
        return copy_values(fields, na, na, na, na, na);
    const char* ntrip = work.ntrip == hal::NtripRole::Server   ? i18n::text(TextId::NtripServer)
                        : work.ntrip == hal::NtripRole::Client ? i18n::text(TextId::NtripClient)
                                                              : na;
    copy_values(fields, i18n::text(work.mode == hal::WorkMode::Rover ? TextId::WorkModeRover : TextId::WorkModeBase),
                on_off(work.radio_on), ntrip, "-", "-");
    if (work.ntrip == hal::NtripRole::None)
        return;
    if (work.ntrip_ip != std::array<uint8_t, 4>{})
        format_ip(fields[3], work.ntrip_ip);
    identifier(fields[4], work.ntrip_mountpoint, "-");
    shorten(fields[4], font, 0, full_width); // 五行时右栏只容得下一行换行值
}

void gps_values(Fields& fields, const hal::GNSSState& gnss, const char* na) {
    if (!gnss.position_valid)
        return copy_values(fields, na, na, na);
    app::format_fixed(fields[0], field_capacity, gnss.latitude, 6);
    app::format_fixed(fields[1], field_capacity, gnss.longitude, 6);
    app::format_fixed(fields[2], field_capacity, gnss.altitude, 2, " m");
}

void wifi_values(Fields& fields, const hal::WifiState& wifi, const lv_font_t* font, const char* na) {
    const char* status = wifi.pending ? "..." : on_off(wifi.on);
    if (!wifi.valid)
        return copy_values(fields, na, status, na);
    copy_text(fields[1], field_capacity, status);
    const char* prefix = wifi.station ? "STA-" : "AP-";
    const int length = static_cast<int>(strnlen(wifi.ssid.data(), wifi.ssid.size()));
    std::snprintf(fields[0], field_capacity, "%s%.*s", prefix, length, wifi.ssid.data());
    const auto prefix_length = static_cast<uint32_t>(std::strlen(prefix));
    if (has_ssid_glyphs(fields[0] + prefix_length, font))
        shorten(fields[0], font, prefix_length, value_width);
    else
        copy_text(fields[0], field_capacity, na);
    format_ip(fields[2], wifi.ip);
}

void battery_values(Fields& fields, const hal::BatteryState& battery, const char* na) {
    if (!battery.valid)
        return copy_values(fields, na, na, na, na);
    app::format_fixed(fields[0], field_capacity, battery.gauge_percent, 1, "%");
    app::format_fixed(fields[1], field_capacity, battery.voltage, 2, " V");
    app::format_fixed(fields[2], field_capacity, battery.temperature, 1, " °C");
    const TextId charge = battery.external_power                         ? TextId::BatteryExternalPower
                          : battery.charge == hal::ChargeState::NotCharging ? TextId::BatteryNotCharge
                          : battery.charge == hal::ChargeState::Fast        ? TextId::BatteryFastCharge
                                                                            : TextId::BatteryNormalCharge;
    copy_text(fields[3], field_capacity, i18n::text(charge));
}

void storage_values(Fields& fields, const hal::RecorderState& recorder, const char* na) {
    if (!recorder.valid)
        return copy_values(fields, na, na, na, na, na);
    copy_text(fields[0], field_capacity, on_off(recorder.recording));
    if (recorder.recording && recorder.name[0])
        identifier(fields[1], recorder.name, na);
    else
        copy_text(fields[1], field_capacity, "-");
    app::format_fixed(fields[2], field_capacity, recorder.space_mb, 0, " MB");
    i18n::option_text(TextId::RecordTypeOptions, recorder.type, fields[3], field_capacity);
    i18n::option_text(TextId::RecordIntervalOptions, recorder.interval, fields[4], field_capacity);
}

void system_values(Fields& fields, const SystemInfosState& state, const char* na) {
    const auto& board = state.version;
    identifier(fields[0], board.firmware, na);
    const auto uptime = board.uptime_s;
    std::snprintf(fields[1], field_capacity, "%02u:%02u:%02u", static_cast<unsigned>(uptime / 3600U),
                  static_cast<unsigned>(uptime / 60U % 60U), static_cast<unsigned>(uptime % 60U));
    unsigned errors = 0;
    for (const auto& result : state.init.results)
        errors += result.status == DataProc::InitializationStatus::Failed;
    std::snprintf(fields[2], field_capacity, "%u", errors);
    identifier(fields[3], board.build, na);
}
} // namespace

void SystemInfosView::create(lv_obj_t* root) {
    static_assert(std::size(sections) == static_cast<size_t>(Section::Count));
    lv_obj_set_scrollable(root, false);
    compact_ = resource_pool::get_font("oswaldBold_12");
    large_ = resource_pool::get_font("oswaldBold_18");

    for (auto& sheet : sheets_)
        create_sheet(sheet, root);
    active_ = 0;
    lv_obj_set_hidden(sheets_[1].card, true);

    for (auto*& stop : stops_) {
        stop = style::box(root, 0, 0, 1, 1, true);
        lv_obj_set_event_bubble(stop, true);
        lv_obj_add_event_cb(stop, on_focus, LV_EVENT_FOCUSED, this);
    }

    section_ = Section::Count;
    select(Section::Work, false);
}

void SystemInfosView::create_sheet(Sheet& sheet, lv_obj_t* root) const {
    sheet.card = style::box(root, 0, card_y, LV_HOR_RES, LV_VER_RES - 2 * card_y);
    style::panel(sheet.card);
    for (auto& row : sheet.rows) {
        row.name = style::label(sheet.card, compact_, name_x, 0, value_x - name_x - 3);
        lv_obj_set_style_text_color(row.name, style::kMuted, 0);
        row.value = style::label(sheet.card, large_, value_x, 0, value_width);
        lv_label_set_long_mode(row.value, LV_LABEL_LONG_MODE_WRAP);
    }
    // 标题卡在字段之上：展开时盖住字段，收窄时让出右栏。
    constexpr int border = 2;
    sheet.rail = style::box(sheet.card, rail_x, rail_y - card_y, rail_width, LV_VER_RES - 2 * rail_y);
    lv_obj_set_style_radius(sheet.rail, 9, 0);
    lv_obj_set_style_bg_color(sheet.rail, style::kPanel, 0);
    lv_obj_set_style_bg_grad_color(sheet.rail, style::kCard, 0);
    lv_obj_set_style_bg_grad_dir(sheet.rail, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(sheet.rail, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(sheet.rail, style::kAccent, 0);
    lv_obj_set_style_border_width(sheet.rail, border, 0);
    // 图标与标题始终在标题卡内水平居中，随宽度变化移动。
    sheet.icon = lv_image_create(sheet.rail);
    lv_obj_set_style_image_recolor(sheet.icon, style::kInfo, 0);
    lv_obj_set_style_image_recolor_opa(sheet.icon, LV_OPA_COVER, 0);
    sheet.title = style::label(sheet.rail, large_, 0, 0, rail_width - 2 * border);
    lv_obj_set_style_text_align(sheet.title, LV_TEXT_ALIGN_CENTER, 0);
    constexpr int origin = rail_y + border;
    lv_obj_align(sheet.title, LV_ALIGN_TOP_MID, 0, 70 - origin);
    const auto caption = [&](int y, lv_color_t color) {
        auto* text = style::label(sheet.rail, compact_, 0, 0, rail_width - 2 * border);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(text, color, 0);
        lv_obj_align(text, LV_ALIGN_TOP_MID, 0, y - origin);
        return text;
    };
    lv_label_set_text_static(style::mark_demo(caption(8, style::kMuted)), "DEMO");
    sheet.number = caption(93, style::kAccent);
    constexpr int segment_width = 6, segment_step = 10;
    constexpr int strip = segment_step * (static_cast<int>(kSections) - 1);
    for (size_t i = 0; i < kSections; ++i) {
        auto* segment = style::box(sheet.rail, 0, 0, segment_width, 3);
        lv_obj_set_style_radius(segment, 1, 0);
        lv_obj_set_style_bg_opa(segment, LV_OPA_COVER, 0);
        lv_obj_align(segment, LV_ALIGN_TOP_MID, segment_step * static_cast<int>(i) - strip / 2, 111 - origin);
        sheet.segments[i] = segment;
    }
}

void SystemInfosView::group_init() {
    select(Section::Work, false);
    utils::focus_controls(stops_);
    start_motion(0);
}

bool SystemInfosView::bind(lv_subject_t* subject) {
    unbind();
    observer_ = lv_subject_add_observer(subject, on_state, this);
    return observer_ != nullptr;
}

void SystemInfosView::leave() {
    unbind();
    finish_motion();
    // 强制卸载可发生在入场动画中；先解除焦点，避免删除焦点对象时自动聚焦下一个。
    if (lv_obj_get_group(stops_.front()))
        utils::leave_focus_group();
}

void SystemInfosView::unbind() {
    if (observer_) {
        lv_observer_delete(observer_);
        observer_ = nullptr;
    }
    state_ = nullptr;
}

void SystemInfosView::on_state(lv_observer_t* observer, lv_subject_t* subject) {
    auto* self = static_cast<SystemInfosView*>(lv_observer_get_user_data(observer));
    self->state_ = static_cast<const SystemInfosState*>(lv_subject_get_pointer(subject));
    self->update(*self->state_);
}

void SystemInfosView::on_focus(lv_event_t* event) {
    auto* self = static_cast<SystemInfosView*>(lv_event_get_user_data(event));
    const auto index = std::find(self->stops_.begin(), self->stops_.end(), lv_event_get_target_obj(event));
    if (index != self->stops_.end())
        self->select(static_cast<Section>(index - self->stops_.begin()), true);
}

void SystemInfosView::scroll(void* var, int32_t value) {
    auto* self = static_cast<SystemInfosView*>(var);
    lv_obj_set_y(self->sheets_[self->active_].card, card_y + self->direction_ * (scroll_distance() - value));
    lv_obj_set_y(self->sheets_[1 - self->active_].card, card_y - self->direction_ * value);
}

void SystemInfosView::squeeze(void* var, int32_t value) {
    auto* self = static_cast<SystemInfosView*>(var);
    const int32_t delta = (rail_wide - rail_width) * value / squeeze_range;
    lv_obj_set_width(self->sheets_[self->active_].rail, rail_wide - delta);
    if (self->direction_)
        lv_obj_set_width(self->sheets_[1 - self->active_].rail, rail_width + delta);
}

void SystemInfosView::start_motion(int direction) {
    direction_ = direction;
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, this);
    lv_anim_set_exec_cb(&animation, squeeze);
    lv_anim_set_values(&animation, 0, squeeze_range);
    lv_anim_set_duration(&animation, squeeze_ms);
    lv_anim_set_path_cb(&animation, lv_anim_path_overshoot);
    bool started = lv_anim_start(&animation) != nullptr;
    if (direction_ && started) {
        lv_anim_set_exec_cb(&animation, scroll);
        lv_anim_set_values(&animation, 0, scroll_distance());
        lv_anim_set_duration(&animation, scroll_ms);
        lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
        lv_anim_set_completed_cb(&animation, [](lv_anim_t* done) {
            static_cast<SystemInfosView*>(done->var)->finish_motion();
        });
        started = lv_anim_start(&animation) != nullptr;
    }
    if (!started)
        finish_motion(); // 动画分配失败时直接显示新页。
}

void SystemInfosView::finish_motion() {
    lv_anim_delete(this, scroll);
    lv_anim_delete(this, squeeze);
    squeeze(this, squeeze_range);
    if (!direction_)
        return;
    scroll(this, scroll_distance());
    direction_ = 0;
    lv_obj_set_hidden(sheets_[1 - active_].card, true);
}

void SystemInfosView::select(Section section, bool animated) {
    if (section_ == section)
        return;
    finish_motion(); // 连续翻页时上一次先落位，再从完整的一页开始。
    int direction = 0;
    if (animated) {
        constexpr auto count = static_cast<int>(Section::Count);
        // 首尾相接：第 6 页到第 1 页仍是“下一页”。
        direction = static_cast<int>(section) == (static_cast<int>(section_) + 1) % count ? 1 : -1;
        active_ = 1 - active_;
        lv_obj_set_hidden(sheet().card, false);
    }
    section_ = section;
    const auto index = static_cast<size_t>(section);
    const auto* image = static_cast<const lv_image_dsc_t*>(resource_pool::get_image(sections[index].image));
    lv_image_set_src(sheet().icon, image);
    lv_obj_align(sheet().icon, LV_ALIGN_TOP_MID, 0, 47 - image->header.h / 2 - rail_y - 2);
    char number[8];
    std::snprintf(number, sizeof(number), "%u / %u", static_cast<unsigned>(index + 1),
                  static_cast<unsigned>(kSections));
    set_text(sheet().number, number);
    for (size_t i = 0; i < kSections; ++i)
        lv_obj_set_style_bg_color(sheet().segments[i], i == index ? style::kAccent : style::kTrack, 0);
    apply_language();
    if (state_)
        update(*state_);
    if (direction)
        start_motion(direction);
}

void SystemInfosView::apply_language() {
    const auto& spec = sections[static_cast<size_t>(section_)];
    auto& rows = sheet().rows;
    lv_label_set_text_static(sheet().title, i18n::text(spec.title));
    for (size_t i = 0; i < rows.size(); ++i) {
        const bool visible = i < spec.fields;
        auto& row = rows[i];
        lv_obj_set_hidden(row.name, !visible);
        lv_obj_set_hidden(row.value, !visible);
        if (visible) {
            char name[32];
            i18n::option_text(spec.names, static_cast<unsigned>(i), name, sizeof(name));
            set_text(row.name, name);
        }
    }
    relayout_ = true;
}

void SystemInfosView::update(const SystemInfosState& state) {
    Fields fields{};
    const char* na = i18n::text(TextId::NotAvailable);
    switch (section_) {
        case Section::Work: work_values(fields, state.work, compact_, na); break;
        case Section::Gps: gps_values(fields, state.gnss, na); break;
        case Section::Wifi: wifi_values(fields, state.wifi, compact_, na); break;
        case Section::Battery: battery_values(fields, state.battery, na); break;
        case Section::Storage: storage_values(fields, state.recorder, na); break;
        case Section::System: system_values(fields, state, na); break;
        case Section::Count: return;
    }
    const size_t count = sections[static_cast<size_t>(section_)].fields;
    const auto& rows = sheet().rows;
    bool changed = relayout_;
    for (size_t i = 0; i < count && !changed; ++i) {
        const auto* label = rows[i].value;
        changed = std::strcmp(lv_label_get_text(label), fields[i]) != 0;
    }
    if (!changed)
        return;
    relayout_ = false;

    struct RowLayout {
        const lv_font_t* font;
        bool stacked;
        int height;
    };
    std::array<RowLayout, std::tuple_size_v<decltype(Sheet::rows)>> layout{};
    // 留出右栏上下空隙，并在紧凑布局中保留基本的行间距。
    const int content_height = LV_VER_RES - 22;
    const int gaps = static_cast<int>(count - 1);
    constexpr int min_gap = 3, max_gap = 8;
    const int compact_height = lv_font_get_line_height(compact_);
    const int large_height = lv_font_get_line_height(large_);
    int total = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& field = fields[i];
        auto& row = layout[i];
        if (measure(field, large_).x <= value_width) {
            row = {large_, false, large_height};
        } else if (measure(field, compact_).x <= value_width) {
            row = {compact_, false, compact_height};
        } else {
            // 超宽值移到字段名下方，在整个右栏换行，文件名等标识符保持完整。
            const int wrapped = measure(field, compact_, full_width).y;
            row = {compact_, true, compact_height + wrapped};
        }
        total += row.height;
    }
    for (size_t i = count; i > 0 && total + min_gap * gaps > content_height; --i) {
        auto& row = layout[i - 1];
        if (row.font == large_) {
            total -= large_height - compact_height;
            row = {compact_, false, compact_height};
        }
    }
    const int gap = std::max(0, std::min(max_gap, (content_height - total) / gaps));
    int y = (LV_VER_RES - total - gap * gaps) / 2 - card_y;
    for (size_t i = 0; i < count; ++i) {
        const auto& row = layout[i];
        auto* name = rows[i].name;
        auto* value = rows[i].value;
        lv_obj_set_y(name, row.stacked ? y : y + (row.height - compact_height) / 2);
        lv_obj_set_pos(value, row.stacked ? name_x : value_x, row.stacked ? y + compact_height : y);
        lv_obj_set_width(value, row.stacked ? full_width : value_width);
        if (lv_obj_get_style_text_font(value, LV_PART_MAIN) != row.font)
            lv_obj_set_style_text_font(value, row.font, 0);
        set_text(value, fields[i]);
        y += row.height + gap;
    }
}
