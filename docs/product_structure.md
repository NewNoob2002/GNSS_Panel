# 多产品工程结构

同一 HC32F460xE 板卡系列上的三个产品共用一套源码，每次 CMake 配置只构建一个产品（`PRODUCT` 缓存变量）。

| 产品 | 来源分支 | 屏幕 | 版本 | 镜像前缀 | Preset |
|---|---|---|---|---|---|
| X1 | `X1_Panel_dev`（1.30） | 无，按键 + LED | 1.30 | `MCU_LED` | `x1-debug` / `x1-release` |
| X1Pro | `newFrameworkX1pro` | AMOLED 294×126，LVGL | 3.0.0 | `MCU_PRO` | `x1pro-*`（`gcc-*` 为别名） |
| XBase | `newFrameworkXbase`（2.4.6） | 同 X1Pro | 3.0.0 | `MCU_XBASE` | `xbase-*` |

版本由各产品 `product.cmake` 单一提供：固件目标为 `<镜像前缀>_<版本>.elf`，生成头文件将其保存为 `SOFTWARE_VERSION "V<版本>"`；Board 模拟器用 `[0-9.]+` 正则读取同一值。3.0.0 对应 `V3.0.0`（6 字节），可装入运行时 16 字节及 INFO1 协议 10 字节软件版本字段，无须改变报文布局。发布变化见[发布说明](release_notes.md)。

## 目录与依赖

```text
App/                      共享应用（本仓库为唯一来源）
  Service/{DataProc,HAL,i18n}/ 核心服务、设备契约与多语言文本（无 LVGL 部分保留原目标）
  UI/                     各页面、StatusBar、BatteryWarning、Common、Resource；AppFactory 与 PageList.inc 显式安装九页，_Template 为主机编译模板
  Utils/                  FixedFormat、ButtonGesture、Log、lv_anim_label、lv_ext
  tests/                  无 LVGL 核心测试
Frameworks/               跨平台框架：DataBroker、DeviceManager、PageManager、ResourceManager
External/lvgl/            上游 LVGL 9.6.0 源码与原样构建文件（CMakeLists.txt、env_support/cmake/、Kconfig；不含平台 lv_conf.h 与 porting/）
Vendor/HC32/
  Platform/               CMSIS 启动（hc32::cmsis）、DDL/ 小华 LL 库（hc32::ddl）、Peripherals/ 原生外设驱动（hc32::peripherals）、Devices/ 板级器件驱动（hc32::devices：Bq40z50、Mp2762a）、System/ 系统与运行时胶水（hc32::system）、Config/（hc32::board：board_pins.h 主板引脚、board_peripherals 板级外设实例）、共用 HAL/（hc32::hal、hc32::power_policy）与 State/（hc32::state）
  Libraries/              第三方库（MillisTaskManager、Parser、SEGGER_RTT、easylogger、MultiButton），各组件自行定义 CMake 目标
  Comm/                   I2C 从机传输 + 面板帧协议核心（hc32::comm、hc32::protocol）
  Display/                带屏产品入口（hc32::display）、显示协议表（hc32::display_protocol）、显示 HAL，以及 AppPlatform/（hc32::app_platform：DeviceManager 设备对象 + 初始化步骤）、Panel/（hc32::panel）、Lvgl/（hc32::lvgl_port）
  Products/<产品>/        product.cmake、product_config.h、产品专属源码
  cmake/portable.cmake    跨平台便携目标定义，供固件、模拟器与主机测试共享
Vendor/Panel/             RM690A0 屏模组参数（尺寸、复位时序、初始化命令），HC32 与 Linux 面板驱动共用
Vendor/Simulator/         唯一 PC SDL 模拟器：SIM_BACKEND=Board（默认，共享应用 + AppPlatform + 固件 HAL_Power.cpp）或 Demo（Linux 演示后端）；配置用自身 lv_conf.h，使用 portable.cmake 链接便携目标
Vendor/Linux/Apps/Display/ RK3506 屏幕应用、Backends/Demo 演示后端与主机测试；配置用 config/lv_conf.h
```

构建组织遵循 [CMake 分层构建架构](build_architecture.md)。`Frameworks/{DataBroker,DeviceManager,PageManager,ResourceManager}/CMakeLists.txt` 分别提供 `fw::databroker`、`fw::devicemanager`、`fw::pagemanager`、`fw::resourcemanager`；App 提供 `app::core`、`app::i18n`、`app::log`、`app::dialplate`、`app::ui`；编译选项统一通过 `proj::options` 提供；HC32 平台按 4.1–4.10 子层拆分并提供 `hc32::*` 别名。主机测试与模拟器通过 `Vendor/HC32/cmake/portable.cmake` 链接便携目标与替身接口，完全消除跨模块按路径编译源文件与全局包含路径。`tests/check_layers.py` 负责自动化分层架构校验。

HC32、Simulator、Linux 与 `tests/` 共用 `cmake/lvgl.cmake` 的 `project_add_lvgl(<lv_conf.h 绝对路径> [DEMOS])`，通过 `LV_BUILD_CONF_PATH` 选择平台配置并原样添加上游目录。控件、字体与绘制格式由 `cmake/lvgl/lv_conf_common.h` 统一开关，各平台的 `lv_conf.h` 只定义内存、刷新周期、断言、日志与监控，再包含该文件；新增控件只改公共文件，三个平台同时生效。平台只链接 `lvgl::lvgl`，Linux benchmark 额外链接 `lvgl::demos`；不再手工收集 LVGL 或 demos 源文件。示例、ThorVG、安装、测试与依赖发现/下载开关统一关闭，`DEMOS` 仅由 `RK3506_LVGL_DEMO=ON` 启用。应用和平台继续使用 `LV_DISABLE_API_MAPPING`，HC32 debug 的 LVGL 继续使用 `-Os`。

依赖只能自上而下：`Products` → `Display`/`Comm` → `Platform`/`Libraries`。`Vendor/HC32/Platform/` 不包含 LVGL 或 `App/` 头文件；为此做了以下解耦：

- LVGL 使用 `lv_tick_set_cb(millis)` 直接读取时基，SysTick 不再调用 `lv_tick_inc()`。
- C++ `operator new` 平台默认走 C 堆（弱符号），带屏产品在 `Vendor/HC32/Display/Lvgl/lvgl_new.cpp` 以强符号改用 LVGL 内存池。
- `HAL::Power_OnCheck(idle)` 由入口传入等待开机期间的刷新函数；显示 DMA 回收 `lv_port_disp_poll()` 由带屏主循环调用。
- `Platform/Peripherals/SpiMaster` 仅提供通用 SPI 主机与可选 TX DMA 原语，显示专用的 SPI/DMA 板级实例（`Display/Panel/board_display`）与面板驱动（`Display/Panel/PanelRm690a0`）放在 `Display/Panel/` 中。

## 产品差异放在哪里

共享构建与架构边界见 [App/ARCHITECTURE.md](../App/ARCHITECTURE.md)：`app::framework` / `app::core` 不依赖 LVGL，`app::ui` 是 UI；固件、主机测试、模拟器与 Linux 端口复用同一个 `App/CMakeLists.txt`。平台通过 `proj::options` 和 `lvgl::lvgl` 提供编译选项与显示库（见 [CMake 分层构建架构](build_architecture.md)）。`app::framework` 汇总组件自有目标中的 DataBroker/DeviceManager，ResourceManager 使用静态数组模板；DataNode 同步分发，最多 32 个节点、32 个独立时钟定时器。资源池公开接口保持不变，当前页面外观见[页面结构与视觉规则](ui_style_and_page_review.md)，LVGL 为 9.6.0，页面管理由加固后的 `Frameworks/PageManager` 编译为 `app_page_manager`，统一拥有页面池、预加载和根栈重置；导航返回值显式与 `RES_TYPE::OK` 比较，页面使用 getter 与 lowerCamelCase 生命周期。`App/` 与 `Frameworks/` 直接在本仓库修改；平台相关行为放在 `Vendor/<平台>`。

1. **功能开关**：`Vendor/HC32/Products/<产品>/product_config.h` 中的 `PRODUCT_*` 宏，经 `mcu_config.h` 被所有源码看到。带屏产品缺少任一开关时 `mcu_config.h` 直接报错，避免 `#if` 未定义被当作 0。
2. **弱符号扩展点**（`Vendor/HC32/Platform/HAL/port/HAL.h`）：`Power_ProductInit`、`Power_ProductUpdate`、`Power_AdjustPercent`、`Key_ProductInit`、`Key_ProductUpdate`。默认无动作，产品源码覆盖（X1：电量补偿、MultiButton 按键动作）。
3. **协议表**：帧校验、ACK 编码、“完整读出后才生效”在 `Vendor/HC32/Comm/panel_protocol.cpp`；产品实现 `panel_protocol_packets()`。X1 见 `Vendor/HC32/Products/X1/x1_protocol.cpp`，X1Pro/XBase 共用 `Vendor/HC32/Display/display_protocol.cpp`。
   每种报文的载荷是一个 packed 结构体（通用的 `PanelInfoPayload`/`PanelStatusPayload`/`PanelSetAck`/`PanelFlagRequest` 在 `panel_protocol.h`，带屏专用的 `Display*Payload` 在 `display_protocol.h`），用 `static_assert` 固定长度与关键偏移；处理函数用 `panel_request<T>()` 读请求、`panel_write()` 写响应（按值拷贝，不做指针转换）。新增字段时改结构体并更新断言，报文长度与表项都取 `sizeof`。`tests/firmware_tests.cpp` 的 `test_wire_offsets` 按协议偏移直接检查字节，结构体改错会在这里失败。
4. **产品专属源码**：放在产品目录并在其 `CMakeLists.txt` 中加入 `hc32_product`。

| 开关 | X1 | X1Pro | XBase |
|---|---|---|---|
| `PRODUCT_HAS_DISPLAY` | 0 | 1 | 1 |
| `PRODUCT_LED_BATTERY_BEFORE_POWER_ON` | 0 | 1 | 1 |
| `PRODUCT_MONITOR_PERIOD_MS` | 10 | 15 | 15 |
| `PRODUCT_PROTOCOL_WIFI_CONTROL`（0x0B） | – | 1 | 0 |
| `PRODUCT_PROTOCOL_SATELLITE`（0x0D） | – | 1 | 0 |
| `PRODUCT_PAGE_STAR_MAP` | – | 1 | 0 |
| `PRODUCT_PAGE_BATTERY_WARNING` | – | 1 | 0 |
| `PRODUCT_SHUTDOWN_WIFI_BUTTON` | – | 1 | 0 |
| `PRODUCT_RECORD_SETTINGS` | – | 1 | 0 |
| `PRODUCT_DISPLAY_X_SHIFT`（画面右移像素，偶数） | – | 4 | 0 |

`PRODUCT_DISPLAY_X_SHIFT`：X1Pro 外壳遮挡屏幕左缘，`lv_port_disp.cpp` 刷新时把画面在玻璃上整体右移 4 px，右侧移出的 4 列（各页面右侧留白）不发送，左缘保持黑色；RM690A0 窗口须 2 像素对齐，故只能取偶数。已在 X1Pro 实机确认显示正常。

XBase 的差异取自其分支相对分叉点的产品级改动（无星图/过温告警页、系统页 Wi-Fi 不可控时置灰、录制类型/间隔不可调、协议无 0x0B/0x0D）。该分支中其余页面改动为代码整理，未合入。

### 新增一个产品

复制最接近的 `Vendor/HC32/Products/<产品>/` 目录，修改 `product.cmake` 与 `product_config.h`，在 `Vendor/HC32/CMakeLists.txt` 的 `HC32_PRODUCTS` 和 `CMakePresets.json` 中登记；需要不同行为时优先新增开关或扩展点。

## 系统状态与所有权

全部运行状态在 `systemInfo`（`Vendor/HC32/Platform/Config/mcu_define.h` 定义类型，`Vendor/HC32/Platform/State/SystemState.{h,cpp}` 持有存储）。`systemInfo` 对所有模块是 `const`，写入按“谁写”分域：

| 域 | 内容 | 写入者 | 入口 |
|---|---|---|---|
| `board` | 软硬件版本、器件在线（BQ40Z50、MP2762A） | HAL I2C 扫描 | `State::Board()` |
| `power` | 电池采样、开关机与关机流程标志 | HAL 电源策略 | `State::Power()`；其它模块经 `HAL::Power_Shutdown()`、`State::Request_ForcedShutdown()`、`State::Host_*()` 请求 |
| `host` | 主控上报：定位、星图、Wi-Fi、录制、工作模式、NTRIP、主控在线 | 面板协议 | `State::Host()` |
| `request` | 面板请求：工作模式、录制启停/设置、Wi-Fi 开关 | 界面（`BusinessDevice`）、X1 按键、低电策略 | `State::Request_*()`；协议 `State::Confirm_*()` |
| `diag` | 报文计数、I2C 错误 | 通信层 | `State::Diagnostics()` |

- 面板请求与主控上报分开保存。请求待确认时，界面与协议响应用请求值（`State::Effective_Work()/Effective_Record()`）；主控上报照常写入 `host`，不再整帧忽略。
- 协议填充响应时记下 revision，主控完整读出后调用 `Confirm_*()`；期间请求又变化则不确认，下次查询再上报。确认后请求值写入 `host`，直到主控下一次上报。
- 线上字段（`radio_change_flag`、`record_op`、`record_change_flag`、`wifi_change_flag`、`wifi_on_off_set`）由协议从 `request` 组装，报文格式不变。
- `tests/check_state_ownership.py`（ctest `state_ownership`）检查各写入口只在其写入者的文件中调用；新增写入者时同步更新该脚本的表。

## 平台层的可复用组件

| 组件 | 位置 | 作用 |
|---|---|---|
| `HAL::Charger` | `Vendor/HC32/Platform/HAL/Charger.{h,cpp}` | 充电控制接口；`Mp2762Charger`（V1.5 主板）与 `GpioCharger`（V1.3 主板）两个实现，`Charger_Get()` 按 I2C 扫描结果选择。温度保护 `Charger_Protect()` 与电量计读取 `Battery_Sample()` 与芯片无关 |
| `PowerPolicy` | `Vendor/HC32/Platform/HAL/PowerPolicy.h` | 关机时序与低电计时（纯逻辑） |
| 电源时序 | `Vendor/HC32/Platform/HAL/HAL_Power.cpp` | 带屏 Startup 开机请求、X1 原始按键长按判定、关机流程、驻留与原地开机、低电量关机；只依赖 GPIO、时基与 `Charger` 的待机切换，固件、主机测试与 PC 模拟器编译同一份 |
| 电池与充电监控 | `Vendor/HC32/Platform/HAL/HAL_Battery.cpp` | BQ40Z50 采样、充电保护与控制、片内温度、看门狗（仅固件与主机测试） |
| `HoldTimer` | `Vendor/HC32/Platform/HAL/HoldTimer.h` | 按住计时；Function 键 2.5 s 强制关机（`HAL_Key.cpp`，三产品共用） |
| `BlinkLed` | `Vendor/HC32/Platform/HAL/BlinkLed.h` | 固定周期闪烁的指示灯 |
| `DomainDevices` / `PowerDevice` / `BusinessDevice` / `StatusDevice` | `Vendor/HC32/Display/AppPlatform/` | 通过 `hal::manager()` 注册 Power、Battery、GNSS、Clock、Work、Recorder、WiFi、Board、Init 九个细设备；BusinessDevice 只做领域采样/命令映射，StatusDevice 提供能力与初始化辅助，二者不以旧聚合名注册；Board 模拟器复用实现 |

### 常见扩展

- **新的主板版本或充电方案**：在 `Charger.cpp` 增加一个 `HAL::Charger` 实现，并在 `Charger_Get()` 中按检测结果返回；电源与 LED 代码不需要改。
- **新的业务数据或命令（带屏）**：共享接口在 `App/Service/HAL/Def/` 的对应领域状态/命令中增加，经 DataProc 暴露给 UI；在 `BusinessDevice` 的对应采样函数和 `execute()` 中映射：读 `systemInfo.host` 或 `State::Effective_*()`，写经 `State::Request_*()`；主控上报的新字段加到 `HostReport_t` 并在 `display_protocol.cpp` 收发。
- **产品专属按键动作**：实现 `HAL::Key_ProductInit()/Key_ProductUpdate()`；强制关机等共用行为不要复制。

## 故障记录与复位

接口在 `Vendor/HC32/Platform/System/port/fault.h`，三款产品共用。

- **统一出口**：CPU 异常与 NMI、系统时钟不稳定、屏幕初始化失败、`app_fatal` 都经 `fault_reset()` 或异常处理保存现场，然后软件复位。新的致命错误也走这里，不要写死循环：主循环停住后，电源、按键和主控通信都会失效。
- **现场**：`g_fault_record` 位于保持 RAM，带校验；复位后保留，上电、掉电或 BOR 复位时清空，内容被改写时视为没有记录。Debug 固件启动时打印，Release 固件用调试器读取。
- **连续故障**：连续复位超过 3 次后，每次先停留约 10 s 再复位；稳定运行 60 s 后重新计数。不永久停机，以便主控通过 Boot 的升级窗口恢复固件。停留期间 GPIO 保持原状，不切断主板供电。
- **Boot 版本要求**：依据 `HC32F460xE_Bootloader` 源码，软件复位先进入 Boot 升级窗口。`feat/portability-node2-transport-boundary`（`36ef800`，2026-10-18）在 1 s 内没有升级请求时自动再次复位并启动 App；`main`（`b0dd03a`，2026-08-24）没有这一步，会停留 10 分钟，然后释放 PB3 切断整机供电。`fault_reset()` 与原有的 `app_fatal` 都需要前一种行为，不要搭配 `main` 版 Boot。
  面板现用镜像 `hc32f460_boot.bin`（23,304 字节，SHA-256 `1226827c…e13860f7`）已反汇编核对：1000 ms 无请求即复位进入 App，保持 RAM 的初始化区间为空，不会改写故障记录。Boot 启动后保持 PB3 为高。
- **外部看门狗**：TPL5010 约 60 s 未喂则拉低复位脚。引脚复位不带 SWRF，App 会等待按键开机并断开主板供电，因此只作为最后手段，不用它代替软件复位。
- **实测**（X1Pro，2026-12-22，J-Link 注入，测试时关闭调试使能）：野指针、非法取指和 NMI 触发后约 1.0 s 重新进入 App，现场完整；连续第 5 次故障共 11.0 s（停留 10 s + Boot 1 s）；稳定运行 60 s 后计数清零而现场保留；未读响应在 1998–2019 ms 之间丢弃，随后通信正常。Release 固件的 NMI 路径结果相同。
- **调试器**：调试使能时故障会停在断点，不会自动复位；断开调试器后仍可能保持使能，验证复位行为前应先断电重启。
- **已知行为**：软件复位后会直接开机（与 `app_fatal` 一致），因此待机时发生故障也会开机。

中断只收发数据、计数或置标志，`State::` 的写入全部在主循环完成。

## 产品行为约定

- **上电等待与电源保持**（三产品共用引脚）：普通上电时 `Power_Init()` 将 `POWER_CONTROL_PIN` 配置为输出 LOW，确认开机后才拉 HIGH，给 Linux 主板供电并锁存电源。Type-C 独立供电给 MCU，等待期间主板保持断电；电池供电时 MCU 仅靠按住 Power 键维持，确认前松开不得锁存。带屏产品仅在 Startup 完成 2 s 长按后，经 LVGL 线程调用 `HAL::Power_RequestOn()`，`Power_OnCheck()` 随后退出等待并恢复输出；原始键电平长按不能开机。X1 仍由 HAL 原始键电平长按 2 s 决定。软件复位（SWRF）例外：初始化立即拉 HIGH 并自动开机，保留 Boot 与 `app_fatal` 的直接恢复契约。
- **外部供电关机驻留**（三产品共用 HAL）：断电延时到期后若 MCU 仍有电，清除关机请求、熄灭电源/功能灯、继续充电，置 `ShutdownComplete`。带屏产品由 AppPlatform 上报待机，共享应用重置页面栈回到 Startup；仅当 Startup 完成 2 s 长按后调用 `HAL::Power_RequestOn()` 才原地开机，原始键电平长按不能恢复。X1 保留 HAL 原始电源键长按 2 s 恢复。恢复时重置电源策略、清除主控上报数据（电池采样、器件在线与版本保留）、拉高电源保持与指示灯；带屏后端成功返回后，`dp::Power` 同步发布 `powered_on` 与导航边沿，由 AppNavigator 进入 SystemLoading；后续 PowerDevice 采样不重复生成边沿。关机进行中拒绝开机请求。不使用软件复位开机：Boot 保留 SWRF 会直接开机，且升级窗口会停留约 1 s。
- **电量计不可用时充电**：电量计从未识别时交由充电芯片保护继续充电；在线但样本失效/过期时禁止充电。
- **I2C 从机**：地址 `0x11`、400 kHz、PA3/PA2。主控须写入请求并发 STOP，等待处理后再单独读取，不支持 repeated-start。传输中或总线 BUSY 时 2 s 无进展则重新初始化外设，空闲总线不触发恢复；半帧 250 ms 无新字节后丢弃。
- **未读响应**：面板发布响应后，主控 2 s 内（`SLAVE_RESPONSE_TIMEOUT_MS`）未完整读出则丢弃，后续请求恢复处理；到时前仍拒绝新请求。丢弃不算确认，待确认的面板请求会在下次查询时再次上报。传输进行中或总线 BUSY 时不计时，总线恢复后重新计时。丢弃后再读得到全 0，与没有响应时相同。
- **关机确认**：主控完整读出含关机标志的状态帧（X1Pro/XBase 为 INFO2 `0x02`，X1 为 CTRL `0x02`）即确认，8 s 后断电；X1Pro/XBase 也接受 `0x05`（n=1）。均未确认时从首次请求起 20 s 兜底。

## X1 移植说明

- X1 开机长按由共用电源监控处理（原始键电平 2 s，与 Boot 仓库 X1 契约一致；带屏产品改由 Startup 的 2 s 长按请求）；旧版因 MultiButton 10 ms 调用 5 ms 节拍，实际约 4 s。
- 功能键按住 2.5 s 强制关机，三个产品共用 `Vendor/HC32/Platform/HAL/HAL_Key.cpp`（`HoldTimer`，与旧 X1Pro ButtonEvent 500 ms + 10×200 ms 一致）；旧版 X1 计数用 `LONG_PRESS_START`，实际无法触发，已修正。
- 带屏产品经 `BoardState.capabilities → dp::Version` 提供 HAL 规定的长按时限，AppPlatform 读取同一个 HAL 计时器的已按住时长。全局提示作为只读反馈，HAL 独立提交强制关机请求。
- 电量补偿参数从旧地址 `0x7A000`（Boot V2 元数据 A）改到 App 参数扇区 `0x7E000`，只写首字，读出值不在 0..9 时视为未保存。旧设备上已保存的补偿值不会迁移；Boot 仓库的 X1 App 在该扇区使用不同的记录格式，两者交替烧录时补偿值会失效。
- 补偿差值 ≥ 10 时不采用（旧版写入 RAM 但不保存）。
- 擦除参数扇区时总线保持约 18 ms，期间中断暂停。
- 参数扇区位于 App 区之外（Boot V2 预留的末尾 8 KiB），不占 App 容量；补偿功能代码约 952 B（补偿逻辑 208 B、Flash 辅助 180 B、EFM 驱动 564 B）。

## Flash 容量

片内 512 KiB：Boot 32 KiB | App 456 KiB（`0x8000..0x79FFF`）| 元数据 A/B 各 8 KiB | App 参数 8 KiB。

默认 OEM（singularxyz）实测如下（2026-12-22），`./build.py` 每次编译都会打印最新值，余量下限见[合并前门禁](build_architecture.md#5-构建入口与跨-preset-复用)：

| 产品 | Release Flash / RAM | Debug Flash / RAM |
|---|---|---|
| X1 | 26,528 B（5.7%）/ 19,136 B | 38,988 B（8.3%）/ 21,672 B |
| X1Pro | 301,764 B（64.6%）/ 169,048 B | 354,804 B（76.0%）/ 171,744 B |
| XBase | 301,320 B（64.5%）/ 169,048 B | 354,260 B（75.9%）/ 171,744 B |

Flash 按 `text + data` 统计，总预算 456 KiB；RAM 总量 188 KiB，占用已含预留的堆和栈。

带屏产品的 debug 仅将 LVGL 源码设为 `-Os`（保留调试符号），App 和平台代码继续使用 `-Og`。
三端以整数坐标运行 LVGL；应用通过 `app::format_fixed` 格式化温度、电压和坐标，HC32 不再强制链接 newlib 浮点格式化。

## 待确认事项

- 故障复位瞬间 PB3 的电平波形未用示波器测量；目前只有主控通信在复位后立即恢复这一间接证据。XBase、X1 未上板验证故障复位。
- X1 与 XBase 未在实板验证，仅有构建、主机测试与（XBase）模拟器结果；X1Pro 3.0.0 已上板验证。
