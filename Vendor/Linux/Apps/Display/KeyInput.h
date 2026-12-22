#pragma once

class App;

/** evdev 实体键到应用按键的映射；没有按键设备时各操作为空。 */
class KeyInput {
  public:
    KeyInput() = default;
    ~KeyInput();
    KeyInput(const KeyInput&) = delete;
    KeyInput& operator=(const KeyInput&) = delete;

    /** device 为 nullptr 时不使用按键。失败时设置 errno。 */
    bool open(const char* device);

    /** 分发队列中的全部按键变化并推进长按计时；设备出错返回 false 并设置 errno。 */
    bool dispatch(App& app);

    /** 供等待使用的描述符；没有设备时为 -1。 */
    int
    fd() const {
        return fd_;
    }

  private:
    int fd_ = -1;
};
