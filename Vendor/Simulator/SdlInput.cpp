#include "SdlInput.h"

#include "App.h"
#include "Backend.h"
#include "Log.h"

namespace {
constexpr uint32_t kPointerPeriodMs = 30;

bool
is_enter(SDL_Keycode key) {
    return key == SDLK_RETURN || key == SDLK_KP_ENTER;
}
} // namespace

SdlInput::~SdlInput() {
    if (indev_) {
        lv_indev_delete(indev_);
    }
}

bool
SdlInput::open(lv_display_t* display) {
    indev_ = lv_indev_create();
    if (!indev_) {
        APP_LOG_E("Sim", "LVGL pointer init failed");
        return false;
    }
    lv_indev_set_type(indev_, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev_, read);
    lv_indev_set_user_data(indev_, this);
    lv_indev_set_display(indev_, display);
    lv_timer_set_period(lv_indev_get_read_timer(indev_), kPointerPeriodMs);
    return true;
}

void
SdlInput::read(lv_indev_t* indev, lv_indev_data_t* data) {
    const auto* self = static_cast<const SdlInput*>(lv_indev_get_user_data(indev));
    data->point = self->point_;
    data->state = self->state_;
}

bool
SdlInput::dispatch(App& app) {
    bool running = true;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_QUIT: running = false; break;
            case SDL_KEYDOWN:
                if (!event.key.repeat && !on_key_down(app, event.key)) {
                    running = false;
                }
                break;
            case SDL_KEYUP: on_key_up(app, event.key.keysym.sym); break;
            case SDL_MOUSEWHEEL:
                if (event.wheel.y != 0) {
                    app.on_input(event.wheel.y > 0 ? App::InputAction::PreviousFocus : App::InputAction::NextFocus);
                }
                break;
            case SDL_MOUSEMOTION: point_ = {event.motion.x, event.motion.y}; break;
            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP: on_mouse_button(app, event.button); break;
            case SDL_WINDOWEVENT:
                if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    on_focus_lost(app);
                }
                break;
            default: break;
        }
    }
    return running;
}

/** 返回 false 表示用户要求退出。 */
bool
SdlInput::on_key_down(App& app, const SDL_KeyboardEvent& event) {
    const SDL_Keycode key = event.keysym.sym;
    switch (key) {
        case SDLK_q: return false;
        case SDLK_RIGHT:
        case SDLK_DOWN: app.on_input(App::InputAction::NextFocus); break;
        case SDLK_LEFT:
        case SDLK_UP: app.on_input(App::InputAction::PreviousFocus); break;
        case SDLK_ESCAPE: app.on_input(App::InputAction::Back); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if (event.keysym.mod & KMOD_CTRL) {
                app.on_input(App::InputAction::Commit);
            } else if (!enter_down_) {
                enter_down_ = true;
                backend::set_power_key(true);
                app.on_input(App::InputAction::Press);
            }
            break;
        default: backend::on_key(key); break;
    }
    return true;
}

void
SdlInput::on_key_up(App& app, SDL_Keycode key) {
    if (is_enter(key) && enter_down_) {
        enter_down_ = false;
        backend::set_power_key(false);
        app.on_input(App::InputAction::Release);
    }
}

void
SdlInput::on_mouse_button(App& app, const SDL_MouseButtonEvent& event) {
    const bool pressed = event.type == SDL_MOUSEBUTTONDOWN;
    point_ = {event.x, event.y};
    if (event.button == SDL_BUTTON_RIGHT && pressed) {
        app.on_input(App::InputAction::Back);
    } else if (event.button == SDL_BUTTON_MIDDLE) {
        backend::set_power_key(pressed);
        app.on_input(pressed ? App::InputAction::Press : App::InputAction::Release);
    } else if (event.button == SDL_BUTTON_LEFT) {
        state_ = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        lv_timer_ready(lv_indev_get_read_timer(indev_));
    }
}

/** 失焦后收不到松开事件，主动取消按下状态。 */
void
SdlInput::on_focus_lost(App& app) {
    enter_down_ = false;
    backend::set_power_key(false);
    app.cancel_input();
    state_ = LV_INDEV_STATE_RELEASED;
    lv_indev_reset(indev_, nullptr);
}
