# GNSS_Panel

**基于 HC32F460xE 的嵌入式 UI 系统框架，集成原生外设驱动与 HAL、LVGL 9 界面库、X-TRACK 风格应用框架及跨平台模拟器。**

![MCU](https://img.shields.io/badge/MCU-HC32F460-blue.svg)
![UI](https://img.shields.io/badge/UI-LVGL_v9.6.0-orange.svg)
![Build](https://img.shields.io/badge/Build-CMake_%2B_arm--none--eabi--gcc-green.svg)
![License](https://img.shields.io/badge/License-MIT-yellow.svg)

## 📖 项目简介

> 本项目是为小华半导体 (XHSC) HC32F460xE 系列开发的综合性嵌入式软件框架。应用层整体架构参照开源项目 [X-TRACK](https://github.com/FASTSHIFT/X-TRACK)（分层、节点化数据流、页面 MVP、应用组装），并在类型安全、资源占用和可测试性上做了改进，实现了从底层硬件驱动到高层 UI 交互的解耦设计。
> 核心意义：解决了国产 MCU 在高分 UI 场景下开发效率低、底层驱动与业务逻辑耦合严重的痛点。

X1Pro 与 XBase 当前发布版本为 **3.0.0**，X1 保持 **1.30**；变化见[发布说明](docs/release_notes.md)。

### 3.0.0 新特性

- **开机与导航**：待机到加载页采用 300 ms 纯色过渡；首页入口约 350 ms 展开，返回首帧刷新完成后用完整 350 ms 收回。
- **系统设置**：亮度主卡以五段短线显示 20%–100% 五档感知亮度，右侧采用三行网格；电源窗按住 2 s 确认，底部细进度条显示进度。
- **待机充电**：使用电池平均电流与电压显示充入电池的功率，电流不可用时回退电压。

完整行为、兼容性和验证范围见 [3.0.0 发布说明](docs/release_notes.md#300)。

同一份源码构建三类目标：

| 目标 | 说明 |
|---|---|
| HC32 固件 | `X1`（无屏，`MCU_LED`）、`X1Pro`（带屏，`MCU_PRO`）、`XBase`（带屏，`MCU_XBASE`） |
| PC 模拟器 | SDL2，`Board` 后端（编译 HC32 平台层，模拟 X1Pro/XBase）或 `Demo` 后端 |
| Linux 端口 | `Apps/Display` 屏幕应用（RK3506 显示端口、演示后端与主机测试）、`Apps/Survey` 独立逻辑应用 |

---

## ✨ 核心特性

> 🚀 **UI 引擎**：基于上游 LVGL v9.6.0（RGB565 原生渲染，发送缓冲中交换字节），只使用 v9 原生 API；针对 HC32F460 的 Cortex-M4F 与 96 KB LVGL 内存池做了页面预加载与按需创建。

> 🏗 **X-TRACK 风格应用框架**：`Frameworks/` 提供 PageManager（页面生命周期与切换动画）、DataBroker（同步发布/订阅数据节点与定时器）、DeviceManager（设备注册与 read/write/ioctl）、ResourceManager（静态资源表）。页面按 `UI/PageList.inc` 显式清单安装，并生成类型化的 `PageId`。

> 🔄 **节点化数据流**：`Service/DataProc` 的 Power、Battery、GNSS、Clock、Work、Recorder、WiFi、Version 节点定时从 `Service/HAL` 细粒度设备拉取数据，只在值变化时发布；Init 按需查询初始化步骤并记录结果，Settings 通过命令更新语言与亮度。命令按语义校验，命令与状态使用不同类型，加上两键手势 Button 和导航 PageNavi，共十二个节点。

> 💻 **跨平台开发**：PC 端 SDL2 模拟器可直接运行 HC32 平台层代码，在电脑端预览和调试 UI 与业务逻辑，极大缩短开发周期。

> 🛠 **完善的驱动封装**：
> 基于 `Platform/Peripherals` 原生外设类（`GpioPin`、`I2cMaster`、`SpiMaster`）与板级实例（`board_peripherals`、`board_display`）的底层抽象。
> 硬件驱动支持：GPIO, UART, Flash, OTS, I2C Master/Slave (含面板帧协议), SPI + DMA, RM690A0 面板驱动 (`PanelRm690a0`), BQ40Z50 电量计与 MP2762A 充电芯片等。

> ⚡ **低功耗优化**：主循环内置 `__WFI()` 指令与事件驱动逻辑，平衡性能与功耗。

---

## 😄 界面演示

3.0.0 界面概览（Demo 后端、中立白牌 OEM `neutral`、无窗口 LVGL 渲染，294×126 原尺寸放大 2 倍），从左到右、从上到下：Startup 充电待机、SystemLoading 中立 Logo、Dialplate 主页、StarMap 星图、WorkSettings 工作设置、RecordConfig 记录设置、SystemInfos 设备信息、SystemDash 系统设置。另有 SaveConfig 保存/关机准备页。

![3.0.0 八页界面概览](docs/images/ui-pages.png)

英俄界面对照（左英右俄）：亮度主卡与三行网格、待机 CHG 12.5W、电源按住确认窗、工作设置、记录设置。重启按钮由 Demo 能力提供，HC32 产品仅支持关机；图中的 FW 1.0.0 是 Demo 模拟数据，固件版本由产品配置提供。

![3.0.0 英俄系统设置、充电待机与电源确认](docs/images/ui-settings-bilingual.png)

截图复现命令与页面交互见[页面布局与过渡](docs/ui_style_and_page_review.md#界面预览与重生成)。

## 📂 项目结构说明

> 项目采用分层架构，确保代码的可移植性和可维护性：

```
├── App               # 跨平台共享应用（HC32 带屏固件、模拟器、Linux 共用）
│   ├── Service       #   DataProc 领域节点、HAL 设备契约、i18n 多语言文本
│   ├── UI            #   各页面（Page/Model/View）、StatusBar、BatteryWarning、资源、AppFactory 与 PageList
│   ├── Utils         #   定点格式化、两键手势、日志、动画标签等通用工具
│   └── tests         #   不依赖 LVGL 的核心测试
├── Frameworks        # 跨平台基础框架（DataBroker、DeviceManager、PageManager、ResourceManager）
├── External/lvgl     # 上游 LVGL v9.6.0 源码（不含平台 lv_conf.h 与 porting）
├── Vendor            # 平台实现层
│   ├── HC32          #   HC32F460xE 固件（Platform、Libraries、Comm、Display、Products）
│   ├── Simulator     #   PC 端 SDL2 模拟器（SIM_BACKEND=Board|Demo，SIM_PRODUCT=X1Pro|XBase）
│   └── Linux         #   Apps/Display 屏幕应用、Apps/Survey 逻辑应用
├── cmake             # 工具链文件与公共编译选项（配合根目录 CMakePresets.json）
├── docs              # 架构、产品结构、构建与迁移文档
└── tests             # HC32 主机回归测试（协议、传输、电源、显示应用、各产品协议表、分层检查）
```

依赖方向：UI → Service/DataProc → Service/HAL（仅头文件契约）→ Frameworks；`Vendor/` 实现 HAL 设备并注册到 DeviceManager。`Vendor/HC32/Platform` 由三款产品共享，不依赖 LVGL 与 `App/`。分层规则由 `tests/check_layers.py` 检查。

## 🔨 构建

推荐使用统一脚本 `build.py`（目标取自 `CMakePresets.json`），可一次编译单个或多个固件，打印编译前的版本/工具链信息与编译后的体积、Flash/RAM 占用、产物 SHA-256、告警数和缓存命中率。完整日志与 `summary.json` 保存在 `build/logs/<时间>/`（`build/logs/latest` 指向最近一次，保留 20 次）：

```bash
./build.py                            # 终端内进入交互菜单，回车重复上次命令；菜单选完会打印等效命令
./build.py --list                     # 列出目标；产品简写 x1/x1pro/xbase，分组 hc32/simulator/linux/tests/all
./build.py x1pro                      # X1Pro Debug
./build.py x1pro xbase -c release     # 多个固件的 Release
./build.py hc32 -c all                # 全部固件的 Debug 与 Release
./build.py tests linux-host --test    # 编译并运行主机测试
./build.py --gate                     # 合并前门禁，与 CI 相同；开发中可缩小范围，如 --gate x1pro tests
./build.py x1pro-release -D OEM=demo  # 透传 CMake 变量（写入该构建目录的缓存，之后保持生效）
```

一个目标失败时默认继续编译其余目标（`--fail-fast` 可改为立即停止），最后统一汇总；有失败时退出码为 1。Ctrl+C 会等 Ninja 收尾后输出已完成目标的汇总，退出码为 130。

无参数运行时，只有标准输入和输出都是终端才进入菜单；管道和 CI 中仍列出目标后退出。

安装 `ccache` 后，各 preset 的构建目录共享编译结果：X1Pro 编译过后，XBase 只需编译约 3% 的产品专属文件。未安装时自动退回普通编译。

底层 CMake 用法。顶层按 `PLATFORM=HC32|Simulator|Linux`（默认 `HC32`）分发到 `Vendor/<平台>`。每次配置 HC32 只构建一个产品，`<product>` 为 `x1`、`x1pro` 或 `xbase`：

```bash
cmake --preset <product>-debug        # 或 <product>-release
cmake --build --preset <product>-debug
```

产物位于 `build/<preset>/`（`.elf`、`.map`）和 `build/<preset>/generated/`（`.hex`、`.bin`）。

OEM/白牌通过配置命令追加 `-DOEM=<name>` 选择，例如 `cmake --preset x1pro-release -DOEM=demo`（默认 `singularxyz`；也支持 `rgk`、`neutral`）；客户配置与已生成资源位于 `App/UI/Resource/oem/`，固件构建不运行 Python。

```bash
# PC 模拟器（HC32 Board 后端：X1Pro 或 XBase）
cmake --preset simulator-x1pro        # 或 simulator-xbase
cmake --build --preset simulator-x1pro
./build/simulator-x1pro/bin/main      # 输出在各自构建目录的 bin/，启动时打印按键说明

# PC 模拟器（Demo 后端，可选 --random-status [seed]）
cmake --preset simulator-demo
cmake --build --preset simulator-demo
./build/simulator-demo/bin/main --random-status 42

# Linux 端口主机构建与测试
cmake --preset linux-host && cmake --build --preset linux-host && ctest --test-dir build/linux-host --output-on-failure

# HC32 主机回归测试与共享核心测试
cmake -S tests -B build/host-tests && cmake --build build/host-tests && ctest --test-dir build/host-tests --output-on-failure
cmake -S App/tests -B build/app-core-tests && cmake --build build/app-core-tests && ctest --test-dir build/app-core-tests --output-on-failure

# 分层与状态归属检查（需先配置上述构建目录）
python3 tests/check_layers.py .
python3 tests/check_state_ownership.py .
```

3.0.0 默认主机回归规模：Linux **32 项**、HC32 **19 项**、共享核心 **4 项**；HC32 若额外配置 `SIMULATOR_EXECUTABLE`，会增加一项模拟器冒烟测试。

更多说明：

- 产品差异的组织方式：[docs/product_structure.md](docs/product_structure.md)
- 构建分层与目标命名：[docs/build_architecture.md](docs/build_architecture.md)
- 应用架构与重构方案：[docs/app_architecture_review.md](docs/app_architecture_review.md)、[App/ARCHITECTURE.md](App/ARCHITECTURE.md)
- LVGL 9 迁移记录：[docs/lvgl9_migration.md](docs/lvgl9_migration.md)
- 页面布局与过渡：[docs/ui_style_and_page_review.md](docs/ui_style_and_page_review.md)
- 待机页充电功率：[docs/battery_charging_power.md](docs/battery_charging_power.md)
- 发布说明：[docs/release_notes.md](docs/release_notes.md)

## 🛠 技术深度 (Technical Stack)

> 在本项目中，我完成了以下关键技术任务：

> **硬件抽象层 (HAL) 适配**：将小华官方 DDL 库封装为 `Platform/Peripherals` 原生外设类（`GpioPin`、`I2cMaster`、`SpiMaster`）与共用 HAL 接口，通过 `HAL::HAL_Init()` 统一管理外设生命周期。

> **I2C 通信协议开发**：实现了 I2C 从机传输与面板帧协议（`Comm/`），用于 MCU 与主控之间的可靠数据交换。

> **UI 性能调优**：在 V2.1.0 版本中重构了框架，优化了 LVGL 的 flush_cb 绘制逻辑，提升了 UI 的帧率和响应速度。

> **去 Arduino 化与 LVGL 9 迁移**：移除 Arduino 兼容核心与 Adafruit 库，改用原生外设类；从 LVGL 8.3 升级到 9.6，并控制 HC32 的 RAM/flash 预算。

> **应用框架重构**：参照 X-TRACK 将单体应用拆分为领域数据节点、细粒度 HAL 设备与页面 MVP，节点 ID、命令和状态均类型化，页面导航由 `PageId` 驱动。

> **页面状态机设计**：在 `App_Update` 中实现非阻塞的异步任务处理，确保 UI 刷新与后台数据读取互不干扰。

## 📄 许可证

本项目自有代码以 [MIT 许可证](LICENSE) 发布。`External/` 与 `Vendor/HC32/Libraries/`、`Vendor/HC32/Platform/` 中的第三方组件（LVGL、XHSC DDL、CMSIS、SEGGER RTT、EasyLogger、MultiButton 等）保留各自的许可证。

## 致谢

> 感谢 [@FASTSHIFT](https://github.com/FASTSHIFT/X-TRACK) 贡献的参考设计：[页面生命周期管理](https://github.com/FASTSHIFT/X-TRACK/tree/main/Software/X-Track/USER/App/Utils/PageManager) 与 X-TRACK 应用架构。
