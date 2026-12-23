#pragma once
#include <cstdint>

namespace display {

/** 按键来源；由 parse_key_config() 从 --input 或板型预设得到。 */
struct KeyConfig {
    enum class Source { None, Evdev };

    Source source = Source::None;
    const char* spec = "none"; // 原始文本，用于日志；指向 argv 或静态存储
};

/**
 * 解析按键来源：none 或 evdev 设备路径；空字符串返回 false。
 */
bool parse_key_config(const char* spec, KeyConfig& config);

struct KeyEvent {
    enum class Key { Power, Function };

    Key key;
    bool pressed;
    uint64_t time_ms; // CLOCK_MONOTONIC
};

/** 两个面板按键的统一输入：屏蔽来源差别，不依赖 App。 */
class KeyInput {
  public:
    enum class Result { Event, Empty, Error };

    KeyInput() = default;
    ~KeyInput();
    KeyInput(const KeyInput&) = delete;
    KeyInput& operator=(const KeyInput&) = delete;

    /** 每个对象只打开一次；Source::None 时成功且不产生事件。失败时设置 errno。 */
    bool open(const KeyConfig& config);

    /** 取出下一个按键变化；应反复调用到 Empty。Error 时设置 errno。 */
    Result read(KeyEvent& event);

    /** 供等待使用的描述符；没有按键时为 -1。 */
    int
    fd() const {
        return evdev_fd_;
    }

  private:
    KeyConfig::Source source_ = KeyConfig::Source::None;
    int evdev_fd_ = -1;
};

} // namespace display
