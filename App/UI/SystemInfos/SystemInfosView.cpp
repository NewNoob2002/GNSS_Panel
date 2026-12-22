#include "SystemInfosView.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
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
    {TextId::SystemWorkTitle, TextId::SystemWorkInfo, "workmode", 3},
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

// 最长的定长字段为 BoardState::build；缺字形或不可打印字节以 0x 开头的十六进制保留原值。
constexpr size_t field_capacity = 2 * sizeof(hal::BoardState::build) + 3;
struct Field {
    char text[field_capacity]{};
    int letter_space = 0;
};
using Fields = std::array<Field, 5>;

const char* on_off(bool value) {
    return i18n::text(value ? TextId::StatusOn : TextId::StatusOff);
}

void set_text(lv_obj_t* label, const char* text) {
    if (std::strcmp(lv_label_get_text(label), text) != 0)
        lv_label_set_text(label, text);
}

lv_point_t measure(const char* text, const lv_font_t* font, int spacing, int width = LV_COORD_MAX) {
    lv_point_t size;
    lv_text_get_size(&size, text, font, spacing, 0, width, LV_TEXT_FLAG_NONE);
    return size;
}

template <size_t N>
void identifier(Field& field, const std::array<char, N>& input, const lv_font_t* font, const char* prefix = "") {
    const size_t length = strnlen(input.data(), N);
    const size_t prefix_length = std::strlen(prefix);
    std::memcpy(field.text, prefix, prefix_length);
    auto* output = field.text + prefix_length;
    std::memcpy(output, input.data(), length);
    output[length] = '\0';

    for (uint32_t i = 0; i < length;) {
        const auto start = i;
        const auto codepoint = lv_text_encoded_next(output, &i);
        const unsigned encoded_size = codepoint < 0x80 ? 1 : codepoint < 0x800 ? 2 : codepoint < 0x10000 ? 3 : 4;
        lv_font_glyph_dsc_t glyph{};
        if (i - start == encoded_size && codepoint >= ' ' && lv_font_get_glyph_dsc(font, &glyph, codepoint, 0)
            && !glyph.is_placeholder)
            continue;
        constexpr char hex[] = "0123456789abcdef";
        *output++ = '0';
        *output++ = 'x';
        for (size_t j = 0; j < length; ++j) {
            const auto byte = static_cast<unsigned char>(input[j]);
            *output++ = hex[byte >> 4];
            *output++ = hex[byte & 15];
        }
        *output = '\0';
        field.letter_space = -1;
        return;
    }
}

// SSID 保留 STA/AP 前缀，从中间缩短，始终沿 UTF-8 码点边界保留两端。
void shorten_ssid(Field& field, const lv_font_t* font, uint32_t prefix) {
    if (measure(field.text, font, field.letter_space).x <= value_width)
        return;

    std::array<uint32_t, field_capacity> offsets{};
    offsets[0] = prefix;
    size_t count = 0;
    for (uint32_t i = prefix; field.text[i];) {
        lv_text_encoded_next(field.text, &i);
        offsets[++count] = i;
    }
    char shortened[field_capacity];
    for (size_t removed = 1; removed + 1 < count; ++removed) {
        const size_t keep = count - removed;
        const auto head = offsets[(keep + 1) / 2];
        const auto tail = offsets[count - keep / 2];
        std::snprintf(shortened, sizeof(shortened), "%.*s...%s", static_cast<int>(head), field.text, field.text + tail);
        if (measure(shortened, font, field.letter_space).x <= value_width) {
            std::strcpy(field.text, shortened);
            return;
        }
    }
}

template <typename... Texts>
void copy_values(Fields& fields, Texts... texts) {
    size_t i = 0;
    (std::strcpy(fields[i++].text, texts), ...);
}

void work_values(Fields& fields, const hal::WorkState& work, const char* na) {
    if (!work.valid)
        return copy_values(fields, na, na, na);
    const char* ntrip = work.ntrip == hal::NtripRole::Server   ? i18n::text(TextId::NtripServer)
                        : work.ntrip == hal::NtripRole::Client ? i18n::text(TextId::NtripClient)
                                                              : na;
    copy_values(fields, i18n::text(work.mode == hal::WorkMode::Rover ? TextId::WorkModeRover : TextId::WorkModeBase),
                on_off(work.radio_on), ntrip);
}

void gps_values(Fields& fields, const hal::GNSSState& gnss, const char* na) {
    if (!gnss.position_valid)
        return copy_values(fields, na, na, na);
    app::format_fixed(fields[0].text, field_capacity, gnss.latitude, 6);
    app::format_fixed(fields[1].text, field_capacity, gnss.longitude, 6);
    app::format_fixed(fields[2].text, field_capacity, gnss.altitude, 2, " m");
}

void wifi_values(Fields& fields, const hal::WifiState& wifi, const lv_font_t* font, const char* na) {
    const char* status = wifi.pending ? "..." : on_off(wifi.on);
    if (!wifi.valid)
        return copy_values(fields, na, status, na);
    std::strcpy(fields[1].text, status);
    identifier(fields[0], wifi.ssid, font, wifi.station ? "STA-" : "AP-");
    shorten_ssid(fields[0], font, wifi.station ? 4 : 3);
    std::snprintf(fields[2].text, field_capacity, "%u.%u.%u.%u", static_cast<unsigned>(wifi.ip[0]),
                  static_cast<unsigned>(wifi.ip[1]), static_cast<unsigned>(wifi.ip[2]),
                  static_cast<unsigned>(wifi.ip[3]));
}

void battery_values(Fields& fields, const hal::BatteryState& battery, const char* na) {
    if (!battery.valid)
        return copy_values(fields, na, na, na, na);
    app::format_fixed(fields[0].text, field_capacity, battery.gauge_percent, 1, "%");
    app::format_fixed(fields[1].text, field_capacity, battery.voltage, 2, " V");
    app::format_fixed(fields[2].text, field_capacity, battery.temperature, 1, " °C");
    const TextId charge = battery.external_power                         ? TextId::BatteryExternalPower
                          : battery.charge == hal::ChargeState::NotCharging ? TextId::BatteryNotCharge
                          : battery.charge == hal::ChargeState::Fast        ? TextId::BatteryFastCharge
                                                                            : TextId::BatteryNormalCharge;
    std::strcpy(fields[3].text, i18n::text(charge));
}

void storage_values(Fields& fields, const hal::RecorderState& recorder, const lv_font_t* font, const char* na) {
    if (!recorder.valid)
        return copy_values(fields, na, na, na, na, na);
    std::strcpy(fields[0].text, on_off(recorder.recording));
    if (recorder.recording && recorder.name[0])
        identifier(fields[1], recorder.name, font);
    else
        std::strcpy(fields[1].text, "-");
    app::format_fixed(fields[2].text, field_capacity, recorder.space_mb, 0, " MB");
    i18n::option_text(TextId::RecordTypeOptions, recorder.type, fields[3].text, field_capacity);
    i18n::option_text(TextId::RecordIntervalOptions, recorder.interval, fields[4].text, field_capacity);
}

void system_values(Fields& fields, const SystemInfosState& state, const lv_font_t* font, const char* na) {
    const auto& board = state.version;
    if (board.firmware[0])
        identifier(fields[0], board.firmware, font);
    else
        std::strcpy(fields[0].text, na);
    const auto uptime = board.uptime_s;
    std::snprintf(fields[1].text, field_capacity, "%02u:%02u:%02u", static_cast<unsigned>(uptime / 3600U),
                  static_cast<unsigned>(uptime / 60U % 60U), static_cast<unsigned>(uptime % 60U));
    unsigned errors = 0;
    for (const auto& result : state.init.results)
        errors += result.status == DataProc::InitializationStatus::Failed;
    std::snprintf(fields[2].text, field_capacity, "%u", errors);
    if (board.build[0])
        identifier(fields[3], board.build, font);
    else
        std::strcpy(fields[3].text, na);
}
} // namespace

void SystemInfosView::create(lv_obj_t* root) {
    static_assert(std::size(sections) == static_cast<size_t>(Section::Count));
    lv_obj_set_scrollable(root, false);
    compact_ = resource_pool::get_font("oswaldBold_12");
    large_ = resource_pool::get_font("oswaldBold_18");

    auto* panel = style::box(root, 0, 4, LV_HOR_RES, LV_VER_RES - 8);
    style::panel(panel);
    auto* rail = style::box(root, rail_x, 6, rail_width, LV_VER_RES - 12);
    lv_obj_set_style_radius(rail, 9, 0);
    lv_obj_set_style_bg_color(rail, style::kPanel, 0);
    lv_obj_set_style_bg_grad_color(rail, style::kCard, 0);
    lv_obj_set_style_bg_grad_dir(rail, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(rail, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(rail, style::kAccent, 0);
    lv_obj_set_style_border_width(rail, 2, 0);

    icon_ = lv_image_create(root);
    lv_obj_set_style_image_recolor(icon_, style::kInfo, 0);
    lv_obj_set_style_image_recolor_opa(icon_, LV_OPA_COVER, 0);

    auto* demo = style::mark_demo(style::label(root, compact_, rail_x + 2, 8, rail_width - 4));
    lv_obj_set_style_text_color(demo, style::kMuted, 0);
    lv_obj_set_style_text_align(demo, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(demo, "DEMO");
    title_ = style::label(root, large_, rail_x + 2, 70, rail_width - 4);
    lv_obj_set_style_text_align(title_, LV_TEXT_ALIGN_CENTER, 0);
    number_ = style::label(root, compact_, rail_x + 2, 93, rail_width - 4);
    lv_obj_set_style_text_color(number_, style::kAccent, 0);
    lv_obj_set_style_text_align(number_, LV_TEXT_ALIGN_CENTER, 0);

    for (size_t i = 0; i < segments_.size(); ++i) {
        auto* segment = style::box(root, rail_x + 9 + 10 * i, 111, 6, 3, true);
        lv_obj_set_style_radius(segment, 1, 0);
        lv_obj_set_style_bg_opa(segment, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(segment, style::kBorder, 0);
        lv_obj_set_style_bg_color(segment, style::kAccent, LV_STATE_FOCUSED);
        lv_obj_set_event_bubble(segment, true);
        lv_obj_add_event_cb(segment, on_focus, LV_EVENT_FOCUSED, this);
        segments_[i] = segment;
    }

    for (auto& row : rows_) {
        row.name = style::label(root, compact_, name_x, 0, value_x - name_x - 3);
        lv_obj_set_style_text_color(row.name, style::kMuted, 0);
        row.value = style::label(root, large_, value_x, 0, value_width);
        lv_label_set_long_mode(row.value, LV_LABEL_LONG_MODE_WRAP);
    }
    section_ = Section::Count;
    select(Section::Work);
}

void SystemInfosView::group_init() {
    select(Section::Work);
    utils::focus_controls(segments_);
}

bool SystemInfosView::bind(lv_subject_t* subject) {
    unbind();
    observer_ = lv_subject_add_observer(subject, on_state, this);
    return observer_ != nullptr;
}

void SystemInfosView::leave() {
    unbind();
    // 强制卸载可发生在入场动画中；先解除焦点，避免删除位置段时自动聚焦下一段。
    if (lv_obj_get_group(segments_.front()))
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
    const auto index = std::find(self->segments_.begin(), self->segments_.end(), lv_event_get_target_obj(event));
    if (index != self->segments_.end())
        self->select(static_cast<Section>(index - self->segments_.begin()));
}

void SystemInfosView::select(Section section) {
    if (section_ == section)
        return;
    section_ = section;
    const auto index = static_cast<size_t>(section);
    const auto* image = static_cast<const lv_image_dsc_t*>(resource_pool::get_image(sections[index].image));
    lv_image_set_src(icon_, image);
    lv_obj_set_pos(icon_, rail_x + (rail_width - image->header.w) / 2, 47 - image->header.h / 2);
    char number[8];
    std::snprintf(number, sizeof(number), "%u / %u", static_cast<unsigned>(index + 1),
                  static_cast<unsigned>(segments_.size()));
    set_text(number_, number);
    apply_language();
    if (state_)
        update(*state_);
}

void SystemInfosView::apply_language() {
    const auto& spec = sections[static_cast<size_t>(section_)];
    lv_label_set_text_static(title_, i18n::text(spec.title));
    for (size_t i = 0; i < rows_.size(); ++i) {
        const bool visible = i < spec.fields;
        auto& row = rows_[i];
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
        case Section::Work: work_values(fields, state.work, na); break;
        case Section::Gps: gps_values(fields, state.gnss, na); break;
        case Section::Wifi: wifi_values(fields, state.wifi, compact_, na); break;
        case Section::Battery: battery_values(fields, state.battery, na); break;
        case Section::Storage: storage_values(fields, state.recorder, compact_, na); break;
        case Section::System: system_values(fields, state, compact_, na); break;
        case Section::Count: return;
    }
    const size_t count = sections[static_cast<size_t>(section_)].fields;
    bool changed = relayout_;
    for (size_t i = 0; i < count && !changed; ++i) {
        const auto* label = rows_[i].value;
        changed = std::strcmp(lv_label_get_text(label), fields[i].text) != 0
                  || lv_obj_get_style_text_letter_space(label, LV_PART_MAIN) != fields[i].letter_space;
    }
    if (!changed)
        return;
    relayout_ = false;

    struct RowLayout {
        const lv_font_t* font;
        bool stacked;
        int height;
    };
    std::array<RowLayout, rows_.size()> layout{};
    const int content_height = LV_VER_RES - 10;
    const int compact_height = lv_font_get_line_height(compact_);
    const int large_height = lv_font_get_line_height(large_);
    int total = 0;
    for (size_t i = 0; i < count; ++i) {
        const auto& field = fields[i];
        auto& row = layout[i];
        if (field.letter_space == 0 && measure(field.text, large_, 0).x <= value_width) {
            row = {large_, false, large_height};
        } else if (measure(field.text, compact_, field.letter_space).x <= value_width) {
            row = {compact_, false, compact_height};
        } else {
            // 超宽值移到字段名下方，在整个右栏换行，文件名等标识符保持完整。
            const int wrapped = measure(field.text, compact_, field.letter_space, full_width).y;
            row = {compact_, true, compact_height + wrapped};
        }
        total += row.height;
    }
    for (size_t i = count; i > 0 && total > content_height; --i) {
        auto& row = layout[i - 1];
        if (row.font == large_) {
            total -= large_height - compact_height;
            row = {compact_, false, compact_height};
        }
    }
    const int gap = std::max(0, std::min(8, (content_height - total) / static_cast<int>(count - 1)));
    int y = (LV_VER_RES - total - gap * static_cast<int>(count - 1)) / 2;
    for (size_t i = 0; i < count; ++i) {
        const auto& row = layout[i];
        auto* name = rows_[i].name;
        auto* value = rows_[i].value;
        lv_obj_set_y(name, row.stacked ? y : y + (row.height - compact_height) / 2);
        lv_obj_set_pos(value, row.stacked ? name_x : value_x, row.stacked ? y + compact_height : y);
        lv_obj_set_width(value, row.stacked ? full_width : value_width);
        if (lv_obj_get_style_text_font(value, LV_PART_MAIN) != row.font)
            lv_obj_set_style_text_font(value, row.font, 0);
        if (lv_obj_get_style_text_letter_space(value, LV_PART_MAIN) != fields[i].letter_space)
            lv_obj_set_style_text_letter_space(value, fields[i].letter_space, 0);
        set_text(value, fields[i].text);
        y += row.height + gap;
    }
}
