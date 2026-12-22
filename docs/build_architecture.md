# CMake 分层构建架构

本文定义仓库的构建分层与依赖规则。目标是让每个模块只通过 CMake 目标暴露接口：依赖方向固定，头文件可见性受控，一个模块改动时，从目标图上就能确定会影响哪些模块。阶段 3.3b（组件 CMake 化）和 3.3c（分层目标）按本文实施，`tests/check_layers.py` 负责自动检查。

## 1. 分层

依赖只能从上层指向下层。同层组件之间不得互相依赖；表中列出的除外。

| 层 | 目录 | 目标（ALIAS 命名） | 允许依赖 |
|---|---|---|---|
| L0 选项 | `cmake/` | `proj::options`（语言标准、告警、`-fno-exceptions/-fno-rtti` 等，按平台定义） | — |
| L1 第三方组件 | `External/lvgl`、`External/spdlog`、各平台 `Libraries/` 中的第三方库 | `lvgl::lvgl`、`lvgl::demos`、`spdlog::spdlog`（上游 CMake）、`hc32::segger_rtt`、`hc32::easylogger`、`hc32::multibutton`、`hc32::parser`、`hc32::millis_task` | L0；需要平台端口的库通过 `*_port` INTERFACE 目标注入（如 easylogger 的输出端口） |
| L2 框架 | `Frameworks/*` | `fw::databroker`、`fw::devicemanager`、`fw::resourcemanager`（INTERFACE）、`fw::pagemanager` | L0、L1（只有 `fw::pagemanager` 可以依赖 `lvgl::lvgl`），以及 `app::log`（日志宏桥接，见 4.3） |
| L3 应用 | `App/` | `app::log`、`app::i18n`、`app::core`（无 LVGL）、`app::spring`（无 LVGL）、`app::lv_spring`、`app::ui`（页面、资源、组件） | L0–L2；`app::core` 不得依赖 `lvgl::lvgl`、`fw::pagemanager`；同层弹簧依赖仅 `app::ui → app::lv_spring → app::spring` |
| L4 平台 | `Vendor/<Platform>/` | 见第 2 节 | L0–L3；只依赖本平台目标，不得依赖其他 `Vendor/` 平台，第 3 节的共享子集除外 |
| L5 产品/可执行 | `Vendor/HC32/Products/*`、各平台入口 | 固件 ELF、模拟器、Linux 可执行与测试 | 任意下层 |

## 2. HC32 平台内部分层（L4）

自下而上：

| 子层 | 目录 | 目标 | 允许依赖 |
|---|---|---|---|
| 4.1 芯片 | `Platform/CMSIS`、`Platform/Config/hc32f4xx_conf.h` | `hc32::cmsis`（头文件、启动文件、`system_hc32f460.c`） | L0 |
| 4.2 驱动库 | `Platform/DDL` | `hc32::ddl` | 4.1 |
| 4.3 系统 | `Platform/System` | `hc32::system`（中断、syscalls、`new`、`delay`、调试宏） | 4.1–4.2，`hc32::segger_rtt`、`hc32::easylogger` |
| 4.4 外设 | `Platform/Peripherals` | `hc32::peripherals`（`GpioPin`、`I2cMaster`、`SpiMaster`、GPIO/UART/Flash/DWT/OTS） | 4.1–4.3 |
| 4.5 器件驱动 | `Platform/Devices`（由 `Libraries/Bq40z50`、`Libraries/Mp2762a` 迁入） | `hc32::devices` | 4.4 |
| 4.6 板级 | `Platform/Config`（`board_pins.h`、`board_peripherals`、`mcu_config.h`） | `hc32::board` | 4.4–4.5 |
| 4.7 状态 | `Platform/State` | `hc32::state`（纯 C++，主机可编译） | L0 及其类型定义所需的最小头文件 |
| 4.8 HAL | `Platform/HAL` | `hc32::hal`（电源策略、充电/电量计、按键、LED、时基） | 4.3–4.7，`hc32::millis_task` |
| 4.9 通信 | `Comm/` | `hc32::comm` | 4.7–4.8，`hc32::parser` |
| 4.10 显示 | `Display/{Lvgl,Panel,AppPlatform}` 与入口/协议表 | `hc32::display_port`（Lvgl、Panel）、`hc32::app_platform`（AppPlatform 设备对象）、`hc32::display` | 4.4–4.9，L3 `app::ui`、`lvgl::lvgl` |
| 5 产品 | `Products/*` | `hc32::product_<name>` + ELF | 全部下层 |

迁入 `Platform/Devices` 是为了消除现有的环：HAL 依赖 Bq40z50/Mp2762a，Bq40z50/Mp2762a 又依赖 `Peripherals/I2cMaster`。迁入后，器件驱动位于外设之上、HAL 之下。

## 3. 跨平台共享子集

模拟器 Board 后端与主机测试需要复用 HC32 中可在主机编译的部分，包括 `State`、电源策略（`HAL_Power.cpp`、`PowerPolicy.h`）和 `AppPlatform` 设备对象。这些部分在 `Vendor/HC32/cmake/portable.cmake` 中定义成目标：`hc32::state`、`hc32::power_policy`、`hc32::app_platform`。HC32 固件、`Vendor/Simulator`、`tests/` 都 `include()` 这个文件并链接上述目标，不再各自按路径编译 HC32 源文件。硬件相关部分由各端用自己的实现或 fake 替换，替换方式是链接不同的 INTERFACE/OBJECT 目标，不靠调整 include 路径顺序来覆盖。

Linux 的 `Vendor/Linux/CMakeLists.txt` 用 `LINUX_APP_DISPLAY`、`LINUX_APP_SURVEY`（默认均为 ON）编排两个应用。`Apps/Display/` 保留 RK3506 屏幕程序与原目标名：`Panel/`、`Platform/`、`Runtime/`（三个屏幕程序共用的命令行、显示会话与事件等待）、`Backends/Demo/` 属于 L4；入口、诊断、benchmark 和测试属于 L5。SDL Demo 继续链接此处的 `linux::demo_backend`，共享应用的界面测试在 `App/tests/ui`，由 `tests/CMakeLists.txt` 传入演示后端后注册（`app_add_ui_tests(linux::demo_backend)`），`Apps/Display/tests` 只留本平台的测试；HC32 主机回归用同一份 `app_add_page_manager_test` 复用页面管理测试。

`Apps/Survey/` 是独立逻辑应用（L5），当前只提供一次性启动入口和 CTest 冒烟；仅依赖标准库，不链接 LVGL、共享 App、Frameworks 或 Display。关闭 Display 后可独立构建，先面向 EG25-G、再移植 RK3506。业务模块和待确认边界见 [Survey README](../Vendor/Linux/Apps/Survey/README.md)；两个应用的数据接缝与协议尚未确定。

## 4. 规则

`Vendor/Panel` 的 L4 `panel::rm690a0` 是 HC32 与 Linux 面板驱动共用的屏模组参数，只有数据；两侧的面板测试各自独立写出期望序列，改表须同时改测试。

`Vendor/HostLog` 的 L4 `host::log` 是 Linux/Simulator 共用的日志适配器，启动时安装同步 sink，只有这两个平台可以链接 `host::log` 和 `External/spdlog` 的 `spdlog::spdlog`（完整上游 v1.17.0，MIT，版本与来源见适配器 CMake）；HC32 禁止包含或链接 spdlog。
`GNSS_LOG_LEVEL=debug|info|warn|error|off` 设置运行时最小日志级别（无效值保留当前值），`GNSS_LOG_COLOR=always|never` 可覆盖默认终端自动颜色；每条已投递消息同步刷新，保证默认 `app_fatal` 在 abort 前完成输出。`app::log_headers` 根据构建配置传播数值 `APP_LOG_COMPILE_LEVEL`（DEBUG=0、INFO=1），`APP_LOG_DEFAULT_LEVEL` 默认与其一致；Release 的 DEBUG 宏不求值实参，直接 API 调用也不能绕过编译下限。未指定构建类型时采用 INFO 策略。

| 平台 | 构建类型 | 默认运行时级别 | 编译裁剪 | 输出 |
|---|---|---|---|---|
| Linux / Simulator | Debug（含未指定构建类型） | DEBUG | App 无；LVGL 仅 WARN 起（TRACE/INFO 刷屏，不编译） | app log → `host::log`/spdlog，同步 stdout |
| Linux / Simulator | Release / RelWithDebInfo / MinSizeRel | INFO | App DEBUG；LVGL 仅 WARN 起 | 同上，环境变量仅能打开仍编译保留的级别 |
| HC32 | Debug，RTT/UART | DEBUG，可用 `HC32_APP_LOG_LEVEL` 调整 | App 无；LVGL 保持 WARN 起 | app log → EasyLogger → RTT/UART |
| HC32 | 非 Debug 或 `HC32_LOG_OUTPUT=NONE` | OFF | 全部 App 日志与 LVGL 日志 | 无 EasyLogger、RTT 或日志 stdio 格式化 |

App、DataProc、UI 与四个 Frameworks 共用此入口，模块名保留为 `DataBroker`、`DeviceManager`、`PageManager`、`ResourceManager` 等。INFO 只记录应用/供应节点/页面安装汇总、导航与电源/充电状态变化；逐对象注册、订阅、资源回退、状态机、动画细节使用 DEBUG。DeviceManager 使用固定设备表，没有动态注册/容量接口；初始化失败为 ERROR，空名称查找为 WARN，允许的缺失设备探测为 DEBUG。错误和分配失败保留 WARN/ERROR。Broker 主节点可能跨越平台 sink 的静态构造/析构生命周期，因此主节点自身的创建/销毁不输出日志；供应节点和页面节点的 DEBUG 细节仍保留。

LVGL 内部通过 `Utils/lv_ext/LvglLog.h` 注册同一回调，使用 `LVGL` 模块名，各平台均只编译 WARN 起（`LV_LOG_LEVEL_WARN`；INFO 的对象创建/重绘细节过于频繁），若临时调低则 TRACE/INFO 映射 DEBUG，WARN/ERROR 保持原等级，USER 映射 INFO。平台 `lv_init()` 后、创建显示/应用之前安装回调，关闭 `LV_LOG_PRINTF`，去掉末尾换行并以固定格式传递原文；HC32 的回调安装前先接入 EasyLogger sink。真正的 CLI 用法、模拟器操作提示和随机种子仍直接输出。

1. **依赖向下、无环**：只能按第 1、2 节的表链接；同层例外必须写进本表。
2. **头文件可见性**：每个目标只把自己的公开头文件目录设为 `PUBLIC`/`INTERFACE`，实现细节用 `PRIVATE`。禁止在全局使用 `include_directories()`，禁止把仓库根目录或上级目录（`..`）作为包含路径。头文件统一按组件目录包含，例如 `#include "DataBroker.h"`。
3. **不跨模块按路径编译**：一个模块需要另一个模块的代码时，链接对方的目标（OBJECT/STATIC/INTERFACE），不得在自己的源文件列表里写 `../Other/xxx.cpp`。
4. **注入点显式化**：平台向上层提供的差异只有三种方式：L0 选项目标、`lvgl::lvgl` 及其 `lv_conf.h` 路径、`*_port` 接口目标。不再依赖父目录预先定义的隐式目标名（现有的 `app_build_options`、`app_lvgl` 改为显式参数或 `proj::options`/`lvgl::lvgl`）。
   - **日志桥接（4.3）**：`Frameworks` 的日志宏通过 `app::log` 输出，这是 L2 → L3 的唯一允许例外。等日志移到更低层（例如独立的 `common::log`）后再取消。
5. **组件自管理**：第三方组件优先使用上游 CMake（LVGL 用 `add_subdirectory`，通过 `LV_BUILD_CONF_PATH` 等选项配置）；没有 CMake 的组件在自身目录维护 `CMakeLists.txt`，父目录只做 `add_subdirectory`。
6. **命名**：每个目标都提供 `<域>::<组件>` 形式的 ALIAS（`proj::`、`lvgl::`、`fw::`、`app::`、`hc32::`、`sim::`、`linux::`），其他目录只链接 ALIAS 名。
7. **可替换头文件唯一提供者**：会被模拟器或测试替身替换的头文件（`HAL.h`、`gpio.h`、`delay.h`、`dwt.h`、`hc32_ll.h`、`platform_debug.h` 等）用尖括号包含，真实版本放在各组件的 `port/` 目录并由 `*_port` 目标提供。每个编译单元对每个这类头文件只能解析到一个包含目录，替换由所链接的目标决定，不依赖包含路径顺序。
8. **自动检查**：`tests/check_layers.py` 通过 CMake File API（codemodel-v2）读取已配置构建目录（`x1pro-debug`、`x1-debug`、`xbase-debug`、`linux-host`、`host-tests`、`simulator-x1pro`）的目标、源文件、包含目录与依赖。目标按定义目录映射到层与 HC32 子层，无法映射的目标直接报错。检查内容包括依赖方向与环、规则 2、3，以及规则 7 的包含歧义。找不到任何构建目录时判为失败。INTERFACE 目标不出现在 codemodel 中，由包含歧义检查间接约束。检查纳入 `tests/` 的 CTest，由 `./build.py --gate` 统一执行。

## 5. 现状差距与完成情况（2026-10-21，3.3c 实施后）

| 问题 | 位置 | 状态 |
|---|---|---|
| App 各目标把 `App/` 与仓库根 `..` 设为 PUBLIC 包含路径，任意头文件都能互相包含 | `App/CMakeLists.txt` | 已完成（3.3c）：各目标仅公开自有目录，统一按组件名包含 |
| App 依赖父目录预先定义的 `app_build_options`、`app_lvgl` | `App/CMakeLists.txt`、各平台 | 已完成（3.3c）：上层统一链接 `proj::options` 与 `lvgl::lvgl` |
| `Frameworks` 源文件由 `App/CMakeLists.txt` 按路径编译，框架没有自己的目标 | `App/CMakeLists.txt` | 已完成（3.3b/3.3c）：各框架组件维护自有目标与 `fw::*` 别名 |
| HC32 平台只有一个 `hc32_platform_headers`（暴露全部子目录）和一个大 OBJECT 目标 | `Vendor/HC32/Platform/CMakeLists.txt` | 已完成（3.3c）：拆分为 4.1–4.10 子层目标 |
| HAL 依赖 `Libraries/` 中的器件驱动，器件驱动又依赖 Platform 的外设，形成环 | `Platform/HAL/*`、`Libraries/{Bq40z50,Mp2762a,MillisTaskManager}` | 已完成（3.3c）：Bq40z50 与 Mp2762a 迁入 `Platform/Devices/`（4.5 子层），端口通过 INTERFACE 注入 |
| 模拟器按路径编译 HC32 的 `HAL_Power.cpp`、`SystemState.cpp`、`AppPlatform/*.cpp`，并把 HC32 多个目录加入包含路径 | `Vendor/Simulator/CMakeLists.txt` | 已完成（3.3c）：通过 `portable.cmake` 链接便携目标与 `sim::hardware_port` |
| 主机测试按路径引用其他模块源文件约 38 处 | `tests/CMakeLists.txt` | 已完成（3.3c）：主机回归全部通过 `portable.cmake` 实例化目标并链接替身接口 |
| LVGL 源文件在 HC32、模拟器、Linux、tests 四处手写收集 | 3.3b 处理 | 已完成（3.3b）：通过上游 CMake 与 `project_add_lvgl` 统一构建 |

## 6. 构建入口与跨 preset 复用

合并前门禁只有一个入口：`./build.py --gate`，本地与 GitHub Actions（`.github/workflows/gates.yml`）执行同一条命令。它编译全部固件的 Debug/Release、模拟器、Linux 与主机测试，运行 CTest 和模拟器冒烟，并在以下情况失败：

- 出现任何编译告警；
- 固件余量低于 `build.py` 的 `MIN_FREE`（Flash 16 KiB、RAM 8 KiB，RAM 占用已含预留的堆和栈）；这一项在普通编译时同样检查；
- 相对 `origin/master` 的改动有多余空白或冲突标记（`External/` 除外）。

新增检查项加到 `build.py` 或对应的 CTest，不在别处另写一份命令清单。仓库目录移动或改名后，`build.py` 会识别旧路径的 CMake 缓存并重新配置。

`build.py` 是统一入口，目标直接读取 `CMakePresets.json`，只为没有 preset 的 `tests/`、`App/tests/` 维护一张小表。它约定 preset 的构建目录为 `build/<preset 名>`，且存在同名 build preset；固件产物名取自 HC32 配置时写入的 `generated/firmware_name.txt`。目标按顺序编译：单个 Ninja 已占满 CPU，且后续目标要命中前一目标写入的缓存。

每个 preset 一棵构建树，因此 LVGL、App 虽然本身就是静态库，仍会在每棵树里各编译一遍。按 2026-11-01 的实测，LVGL 占固件编译 CPU 时间的 74%～85%；X1Pro 与 XBase 约 700 个 Release 对象中只有 5 个内容不同，都来自 `AppPlatform`、`lv_port_disp`、`display_protocol`。

复用由 `cmake/compiler_cache.cmake` 接入的 ccache 完成，不抽取预编译公共库：

- ccache 按预处理结果判断，`product_config.h` 改变内容时受影响的对象自动重编；手工维护的公共库要靠人判断哪些目标与产品无关。`hc32_hal` 含产品开关，X1Pro 与 XBase 目前却编出相同对象，这类目标最容易误判。
- 预编译库需要在产品构建树之外单独构建，直接运行 `cmake --build --preset` 时可能链接到陈旧的库，这些源文件也会从产品的 `compile_commands.json` 中消失，影响 `.clangd` 和 `tests/check_layers.py`。
- 缓存同时覆盖清理重建、切换分支和不同 OEM 下未变化的对象。

跨目录命中依赖 `-ffile-prefix-map=<构建目录>=.` 与 `-fno-working-directory`，否则 Debug 的工作目录会进入 ccache 哈希和 GCC 预处理输出。前者只映射构建目录下的路径，作用于调试信息和 `__FILE__` 等文件名宏；源码目录中的文件不受影响，放在构建目录里的生成源文件的 `__FILE__` 会变成相对路径。配置时先探测编译器是否支持，不支持时缓存只在同一构建目录内生效。CMake 不为 ASM 规则应用 launcher，汇编源不经过缓存。`-DPROJECT_USE_CCACHE=OFF` 可以关闭缓存。

`mcu_config.h` 把 `__DATE__`、`__TIME__` 写入固件，所以两次构建的哈希本来就不同，引用这两个宏的文件也不会被长期复用。比较产物时需固定 `SOURCE_DATE_EPOCH`；上述改动的验证方法是在该条件下比较有缓存与无缓存构建的 `.bin`、`.hex`，六个固件变体的产物完全一致。
