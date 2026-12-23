# RK3506 显示应用

`Vendor/Linux/Apps/Display` 在用户态驱动 294×126 的 RM690A0 屏幕，运行与 HC32 固件相同的页面。

## 代码结构

| 目录 | 职责 |
| --- | --- |
| `main.cpp` | 装配与主循环；把 `KeyInput` 的按键变化送入 App |
| `Runtime/` | 三个屏幕程序共用：命令行与板型预设 `Options`、显示会话 `DisplaySession`、按键输入 `KeyInput`（屏蔽来源差别，不依赖 App）、等待退出信号/按键/超时的 `EventWaiter` |
| `Panel/` | RM690A0 协议与 LVGL 显示端口（软件旋转、字节交换） |
| `Platform/` | 系统调用封装：spidev 与屏幕 GPIO（字符设备 v1）、evdev 按键、GPIO 按键（字符设备 v2）；引脚写法解析 `linux_gpio` 由屏幕与按键共用 |
| `Backends/Business/` | 业务接入接口 `PanelService`：业务数据上屏、屏上操作交给业务 |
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

按键来源由 `--input` 或板型预设选择，两种来源进入应用后行为相同：

| 写法 | 来源 | 按键映射 |
| --- | --- | --- |
| `gpio:POWER,FUNCTION[,high\|low]` | 直接读 GPIO 边沿事件，需 Linux 5.10 及以上 | 两个引脚依次为 Power、Function，须在同一 gpiochip；末项是按下时的电平，默认 `high` |
| `/dev/input/eventN` | evdev（gpio-keys、adc-keys 等） | `KEY_VOLUMEUP`（V+）为 Power，`KEY_VOLUMEDOWN`（V−）为 Function，其他键忽略 |
| `none` | 不使用按键 | — |

- 打样板预设为 `gpio:GPIO1_C6,GPIO1_C7`，评估板预设为 `/dev/input/event0`。
- 直接读 GPIO 时，引脚由本程序独占。设备树加入 `gpio-keys` 后引脚归内核，预设会报 `Device or resource busy`，此时改用 `--input /dev/input/eventN`。
- 去抖统一由应用的 `ButtonGesture` 完成（20 ms），上下拉保持 pinctrl 的配置。
- 启动时已按住的键：GPIO 来源会补报一次按下，evdev 来源不补报。
- `--page` 停用预设按键，与明确指定的按键来源不能同用。

下表以 V+ 代表 Power、V− 代表 Function。

| 操作 | 作用 |
| --- | --- |
| V− 单击 | 下一焦点 |
| V− 双击 | 返回 / 取消（首页无上一级，继续切焦点） |
| V+ 单击 | 选择 |
| 工作页协议/信道上按住 V+ | 连续切换 |
| 待机页按住 V+ 约 2 s | 开机 |

关机、重启等操作在接入业务处理函数前只演示页面，不影响系统电源。按键接线不确定时，先用 `button_probe` 确认，参数与 `--input` 相同，例如 `button_probe gpio:GPIO1_C6,GPIO1_C7`。

## 亮度与息屏

- 屏幕初始化时亮度为 0，首个完整帧推送后用 300 ms 渐亮（每 16 ms 至多一步，曲线与 HC32 相同）；首帧 1 s 内未完成时直接点亮，避免一直黑屏。
- 系统设置的五档亮度经 Board 设备写到屏幕，立即生效；只保存在内存，重启后恢复 100%。
- `DisplaySession::sleep()` / `wake()` 提供息屏与唤醒，唤醒后重绘整屏再渐亮到原亮度。目前没有调用方，也没有自动息屏。

## 业务接入

业务适配层只使用 [PanelService.h](../Apps/Display/Backends/Business/PanelService.h)，不需要改页面。这是进程内接口，与业务进程的通信方式由业务侧确定。

| 方向 | 接口 | 内容 |
| --- | --- | --- |
| 数据上屏 | `panel::publish(state)` | Power、Battery、GNSS、Clock、Work、Recorder、WiFi、Board（版本、运行时长、能力） |
| 屏上操作 | `panel::set_handlers(handlers)` | 开机、关机/重启、工作配置、录制启停、Wi-Fi 开关、启动自检步骤 |

```cpp
int on_work(void* context, const hal::WorkCommand& command) {
    return static_cast<Link*>(context)->send(command) ? DeviceObject::RES_OK : DeviceObject::RES_UNKNOWN;
}

panel::Handlers handlers;
handlers.context = &link;
handlers.work = on_work;
panel::set_handlers(handlers);

// 收到业务数据后，在主循环所在线程调用；校验失败返回 false，屏上保留原值。
panel::publish(work_state);
```

- 某一类数据发布过一次后，屏上只显示业务值；没有发布过的仍是演示值。链路中断时应发布 `valid=false`，不会自动过期。
- 处理函数返回 `RES_OK` 只表示已接受。工作配置、录制和 Wi-Fi 随后显示待确认，直到下一次发布同类数据；周期发布的业务在确认前须自行带上 `pending=true`。
- 已接入数据但没有处理函数的操作会失败，不会改动演示数据。
- 所有接口只能在主循环线程调用，不加锁。业务数据来自其他线程或进程时，由适配层在主循环中取出再发布。
- 界面按固定周期读取（电源 20 ms、电池与 GNSS 200 ms、工作/录制/Wi-Fi 500 ms、版本 1 s），发布更频繁不会更快显示。

## SPI 约束

- SPI mode 3、8 bit、高位在前，硬件 CS0；像素为高字节在前的 RGB565。
- 一次窗口更新从 `0x2A` 到最后一块像素必须保持 CS 有效。实现方式是每次 ioctl 只发一段，非末段置 `cs_change=1`。因此运行期间 **SPI0 不能有其他设备通信**，`flock` 只能阻止同类程序重复打开。
- 单段默认 4096 字节，与内核默认 `spidev.bufsiz` 一致。
- 传输失败不重试，因为可能已发送一部分；屏状态随即作废，程序报错退出。
- 初始化表与 HC32 共用 `Vendor/Panel/rm690a0_init.h`。

速率与缓冲的取值依据见[硬件记录](../board/rk3506j/HARDWARE.md#02-spi-速率与-lvgl-参数2026-12-22打样板经-fpc-直连)。

## 未完成与未验证

- 进程内业务接口已就绪，与业务进程的通信方式待业务侧确定，目前没有适配层，显示的是演示数据。
- 评估板的 `atk` 预设未用当前程序上板，其速率可能过高（见[硬件记录](../board/rk3506j/HARDWARE.md#02-spi-速率与-lvgl-参数2026-12-22打样板经-fpc-直连)）。
- 未打包进 rootfs，没有开机自启。
- 未用示波器测量 SCLK、CS、DC 波形和屏供电输出。
- 未做长时间运行（目标 8 小时）与反复冷启动测试。
