# RK3506 显示应用

`Vendor/Linux/Apps/Display` 在用户态驱动 294×126 的 RM690A0 屏幕，运行与 HC32 固件相同的页面。

## 代码结构

| 目录 | 职责 |
| --- | --- |
| `main.cpp` | 单独运行的 `display_app`：命令行与退出信号，显示演示数据 |
| `Link/` | 与 Survey 的接口 `panel_link.h`、面板线程及主循环 `PanelLoop`（把 `KeyInput` 的按键变化送入 App） |
| `Runtime/` | 三个屏幕程序共用：命令行与板型预设 `Options`、显示会话 `DisplaySession`、按键输入 `KeyInput`（屏蔽来源差别，不依赖 App）、等待停止通知/按键/超时的 `EventWaiter` |
| `Panel/` | RM690A0 协议与 LVGL 显示端口（软件旋转、字节交换） |
| `Platform/` | 系统调用封装：spidev 与屏幕 GPIO（字符设备 v1）、evdev 按键、GPIO 按键（字符设备 v2）；引脚写法解析 `linux_gpio` 由屏幕与按键共用 |
| `Backends/Business/` | `PanelService`：面板线程内部的数据上屏与操作分发，由 `Link/` 使用 |
| `Backends/Demo/` | 演示数据源，未接入业务的部分使用；也供模拟器 Demo 后端与界面测试使用 |
| `Diagnostics/` | `display_test` 测试图、`button_probe` 按键探测、LVGL 基线 |
| `demo/` | LVGL 官方 benchmark（`-DRK3506_LVGL_DEMO=ON` 时单独构建） |
| `tests/` | 屏协议、系统调用故障注入、运行时与演示设备测试；页面测试在 `App/tests/ui` |

渲染、推送、按键与业务轮询都在一个线程。主循环每轮按 LVGL 下一个定时器的到期时间等待，最长 5 ms，按键和退出信号会提前唤醒。

## 交叉编译

目标为 ARM32 硬浮点，板端 glibc 2.38。使用 SDK 的 Buildroot 工具链时：

```sh
cmake -S Vendor/Linux -B build/rk3506 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=<SDK>/buildroot/output/alientek_rk3506/host/share/buildroot/toolchainfile.cmake
cmake --build build/rk3506 -j
```

没有 SDK 时，可换用其他面向 `arm-linux-gnueabihf`、glibc 不高于 2.38 的工具链；2026-12-22 上板的程序用 zig 0.17.1 编译。

## 运行

板型预设给出 SPI 设备、引脚、速率和按键设备，其余选项逐项覆盖；`--help` 列出全部选项。

```sh
./display_app                                   # 打样板（默认 sample）
./display_app --page Pages/SystemDash           # 直接打开某页，仅用于检查显示
./display_app --board atk                       # 评估板，按键 /dev/input/event0
./display_app --input /dev/input/event0         # 打样板设备树配置 gpio-keys 后
./display_app --input none                      # 不使用按键
./display_test                                  # 测试图
```

- 程序独占 spidev（`flock`），重复启动会报错退出。
- SIGINT/SIGTERM 正常退出并释放设备，屏幕保留最后一帧。
- 测试图应为红、绿、蓝、白、黑五条，黄色边框完整，四角依次为左上 `1 TL`、右上 `2 TR`、左下 `3 BL`、右下 `4 BR`。
- benchmark 约 70 s 跑完全部场景后自动退出，并输出实际帧率。

## 按键

按键来源由 `--input`、`panel_config_t.input` 或板型预设选择。启用的按键来源共用应用手势逻辑。

| 写法 | 来源 | 按键映射 |
| --- | --- | --- |
| `gpio:POWER,FUNCTION[,high\|low]` | 直接读 GPIO 边沿事件，需 Linux 5.10 及以上 | 两个引脚依次为 Power、Function，须在同一 gpiochip；末项是按下时的电平，默认 `high` |
| `sysfs:NUMBER,FUNCTION[,high\|low]` | 轮询已导出的电源键，直接读功能键的 GPIO 边沿事件 | Power 使用旧 sysfs 十进制编号，Function 使用 GPIO 引脚写法。末项指定两键按下时的值，默认 `high`。 |
| `/dev/input/eventN` | evdev（gpio-keys、adc-keys 等） | `KEY_VOLUMEUP`（V+）为 Power，`KEY_VOLUMEDOWN`（V−）为 Function，其他键忽略 |
| `none` | 不使用按键 | — |

- 打样板预设为 `gpio:GPIO1_C6,GPIO1_C7`，评估板预设为 `/dev/input/event0`。
- 直接读 GPIO 时，引脚由本程序独占。设备树加入 `gpio-keys` 后引脚归内核，预设会报 `Device or resource busy`，此时改用 `--input /dev/input/eventN`。
- 打样板与旧业务程序共用电源键时，设置 `panel_config_t.input = "sysfs:54,GPIO1_C7"`。业务须先导出 GPIO54、设为输入并保持导出，再调用 `panel_start`。面板仅以只读方式打开 `/sys/class/gpio/gpio54/value`，每轮从偏移 0 采样，功能键 GPIO1_C7 仍由面板独占。若 `value` 尚未出现，`panel_start` 立即失败并设置 `errno = ENOENT`，日志提示业务尚未导出该 GPIO。
- `high` 表示电源键读到 `1`、功能键为高电平时按下，`low` 对应 `0` 和低电平。电源键读值受业务设置的 `active_low` 影响。导出及属性配置由业务管理。
- 运行中若电源键读取失败（例如业务取消导出），面板取消当前按键手势、记录读取错误并退出面板线程。业务进程继续运行，可调用 `panel_stop` 回收线程，恢复 GPIO 导出后再次调用 `panel_start`。独立运行的 `display_app` 会以失败状态退出。
- 打样板上长按电源键约 4～5 秒会触发旧业务逻辑断电。正式版改用内核 `gpio-keys`，面板通过 evdev 读取。
- 去抖统一由应用的 `ButtonGesture` 完成（20 ms），上下拉保持 pinctrl 的配置。
- 启动时已按住的键：GPIO 与 sysfs 来源会补报一次按下，evdev 来源不补报。
- `--page` 停用预设按键，与明确指定的按键来源不能同用。

下表以 V+ 代表 Power、V− 代表 Function。

| 操作 | 作用 |
| --- | --- |
| V− 单击 | 下一焦点 |
| V− 双击 | 返回 / 取消（首页无上一级，继续切焦点） |
| V+ 单击 | 选择 |
| 工作页协议/信道上按住 V+ | 连续切换 |
| 待机页按住 V+ 约 2 s | 开机 |

`display_app` 中的关机、重启等操作只演示页面，不影响系统电源。按键接线不确定时，先用 `button_probe` 确认，参数与 `--input` 相同，例如 `button_probe gpio:GPIO1_C6,GPIO1_C7`。

## 亮度与息屏

- 屏幕初始化时亮度为 0，首个完整帧推送后用 300 ms 渐亮（每 16 ms 至多一步，曲线与 HC32 相同）；首帧 1 s 内未完成时直接点亮，避免一直黑屏。
- 系统设置的五档亮度经 Board 设备写到屏幕，立即生效；只保存在内存，重启后恢复 100%。
- `DisplaySession::sleep()` / `wake()` 提供息屏与唤醒，唤醒后重绘整屏再渐亮到原亮度。目前没有调用方，也没有自动息屏。

## 业务接入

业务程序 Survey（C）把面板作为一个线程运行，最终只有一个可执行文件。业务代码只包含 [panel_link.h](../Apps/Display/Link/panel_link.h)，不接触 LVGL、C++ 或页面。

全部数据在一个结构体 `panel_info_t` 中，由面板加锁保存，按域读写：

| 方向 | 接口 | 内容 |
| --- | --- | --- |
| 业务 → 面板 | `panel_set_*()` | 电源、电池、GNSS、工作配置、NTRIP、录制、Wi-Fi、时钟、版本 |
| 面板 → 业务 | `panel_get_request()` | 工作配置、录制、Wi-Fi 开关、开机/关机/重启；`seq` 变化即为新请求 |
| 业务 → 面板 | `panel_ack()` | 请求的处理结果，0 为成功 |
| 启停 | `panel_start()` / `panel_stop()` / `panel_running()` | 面板线程 |

```c
#include "panel_link.h"

static uint32_t handled[PANEL_REQ_COUNT];

static void poll_panel(void) { /* 在业务线程中周期调用 */
    panel_request_t req;
    panel_get_request(&req);
    if (req.seq[PANEL_REQ_WORK] != handled[PANEL_REQ_WORK]) {
        handled[PANEL_REQ_WORK] = req.seq[PANEL_REQ_WORK];
        const int result = apply_work(&req.work); /* 业务自己的函数 */
        if (result == 0) {
            const panel_work_t now = {true, req.work};
            panel_set_work(&now); /* 先上报新值，再回复 */
        }
        panel_ack(PANEL_REQ_WORK, handled[PANEL_REQ_WORK], result);
    }
}

int main(void) {
    if (panel_start(NULL) != 0) {
        perror("panel"); /* 没有屏幕时业务照常运行 */
    }
    const panel_power_t power = {PANEL_POWER_ON, PANEL_CAUSE_USER};
    panel_set_power(&power);
    /* ... 业务主循环 ... */
    panel_stop();
}
```

- **电源归业务。** 面板只提交开机、关机、重启请求，不操作硬件，也不自行改变状态。业务上报 `PANEL_POWER_ON` 后才离开开机页；接受关机后上报 `PANEL_POWER_SHUTTING`，完成后上报 `PANEL_POWER_OFF` 或直接断电。从未上报时停在开机页。
- **请求与回复。** 提交后屏上立即显示请求值和“等待确认”，期间业务照常周期上报旧值也不会冲掉。回复失败时提示被拒绝并恢复业务值，关机页提示后返回首页。约 16 s 未回复按失败处理，之后可再次操作。
- **每个域由一个线程上报。** `panel_set_*()` 整域覆盖，两个线程写同一域会互相冲掉；不同域互不影响。
- **没有数据就显示 N/A。** 从未上报的域和 `valid=false` 都显示为无数据，不会出现演示值；链路中断时业务应上报 `valid=false`，面板不会自动判断过期。
- **自检页**依次等待工作配置、录制、GNSS、Wi-Fi、版本首次上报，每项最多 5 s，超时记为失败并继续。
- **互不拖累。** 接口只做内存拷贝，不等待刷屏。屏幕、按键出错、页面致命错误或 LVGL 断言失败只结束面板线程，`panel_running()` 变为 false；致命错误时屏幕停在最后一帧，设备不释放，须重启进程才能恢复。段错误等内存错误仍会终止整个进程。
- **启动。** `panel_start()` 在屏幕、按键与应用初始化完成后返回 0；任一步失败返回 -1 并设置 `errno`，此时业务可以不带面板继续运行。启动不读取也不改动业务进程的 `getopt` 状态。
- **信号**由业务处理，面板线程屏蔽全部信号；退出时调用 `panel_stop()`。
- 界面按固定周期读取（电源 20 ms、电池与 GNSS 200 ms、工作/录制/Wi-Fi 500 ms、版本 1 s），上报更频繁不会更快显示。

### 链接到 Survey

CMake 工程加入本目录后链接 `linux::panel_link`。库中有 C++17 代码，最终链接须用 C++ 编译器驱动（CMake 自动处理，Makefile 中用 `$(CXX)` 链接），且与 Survey 使用同一套工具链。

`display_app` 仍可单独运行，显示演示数据，用于检查屏幕和按键；它与 Survey 不能同时占用屏幕。

### 内部结构

`PanelStore` 保存 `panel_info_t`；`PanelAdapter` 在面板线程中取快照，换成页面使用的类型后交给 `Backends/Business/PanelService`，并把屏上操作写成请求；`PanelLoop` 是主循环，`PanelThread` 负责启停。协议编码与页面选项的换算只在 `PanelAdapter` 中。

## SPI 约束

- SPI mode 3、8 bit、高位在前，硬件 CS0；像素为高字节在前的 RGB565。
- 一次窗口更新从 `0x2A` 到最后一块像素必须保持 CS 有效。实现方式是每次 ioctl 只发一段，非末段置 `cs_change=1`。因此运行期间 **SPI0 不能有其他设备通信**，`flock` 只能阻止同类程序重复打开。
- 单段默认 4096 字节，与内核默认 `spidev.bufsiz` 一致。
- 传输失败不重试，因为可能已发送一部分；屏状态随即作废，程序报错退出。
- 初始化表与 HC32 共用 `Vendor/Panel/rm690a0_init.h`。

速率与缓冲的取值依据见[硬件记录](../board/rk3506j/HARDWARE.md#02-spi-速率与-lvgl-参数2026-12-22打样板经-fpc-直连)。

## 未完成与未验证

- 面板线程与业务接口只在主机上用替身设备测试过，尚未与 Survey 链接，也未上板。
- 评估板的 `atk` 预设未用当前程序上板，其速率可能过高（见[硬件记录](../board/rk3506j/HARDWARE.md#02-spi-速率与-lvgl-参数2026-12-22打样板经-fpc-直连)）。
- 未打包进 rootfs，没有开机自启。
- 未用示波器测量 SCLK、CS、DC 波形和屏供电输出。
- 未做长时间运行（目标 8 小时）与反复冷启动测试。
