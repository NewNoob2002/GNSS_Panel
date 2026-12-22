# 共享应用架构

HC32、RK3506 显示应用（`Vendor/Linux/Apps/Display`）和 SDL 模拟器（`Vendor/Simulator`）共用本仓库的 `App/`、`Frameworks/`，不从外部仓库同步。架构参照 X-TRACK `dev_lvgl_v9` 的领域节点与页面 MVP，保留本项目的同步调用、板级时序和页面交互。

## 目录与依赖

`UI → Service/DataProc → Service/HAL → Frameworks`。UI 只直接包含领域契约，不能直接包含 `Service/HAL/` 头文件；`tests/check_layers.py` 检查完整路径、缩短路径和裸头文件名。领域状态可按值复用 HAL 类型，不把平台实现引入应用。

- `App.{h,cpp}` 组装资源、DataProc、PageManager、焦点组、StatusBar、BatteryWarning 和 AppNavigator，并按所有权逆序清理。
- `Service/DataProc/` 包含十二个可销毁节点；`Def/DP_*.h` 提供类型化状态、命令、订阅、pull/notify/receive，节点 ID 集中定义于 `Helper/NodeHelper.h`，创建顺序来自 `DataProc_NodeList.inc`。
- `Service/HAL/HAL_Manager.h` 声明平台实现的 `hal::manager()`；`HAL_Def.h` 提供按值、精确尺寸的设备解码；`Def/HAL_*.h` 定义细设备契约，`PowerObject` 负责电源设备解码。
- `Service/i18n/` 保留 TextId 枚举和编译期语言表；`Utils/` 保存定点格式化、ButtonGesture、日志和动画工具。
- `UI/<页面>/`、`UI/StatusBar/`、`UI/BatteryWarning/` 使用 Page/Model/View；`UI/Common/` 保存 Model、样式与请求反馈，`UI/Resource/` 保存静态资源。`UI/_Template/` 编入 Linux 主机测试但不注册。
- `UI/AppFactory` 按 `PageList.inc` 顺序安装九个路由页；StarMap 按 Version 节点的能力过滤。清单同时生成 PageId，外部路由保持 `Pages/<页面>`。
- `UI/ShutdownHint` 由 InputRouter 管理，按 Version 的强制关机能力创建屏幕顶层提示。输入轮询传入平台的已按住时长，页面手势取消和切页可以独立进行。

## 构建边界

| 目标 | 职责与依赖 |
|---|---|
| `app::log`、`app::i18n` | 日志与语言；依赖 `proj::options` |
| `app::framework` | 汇总 `fw::databroker`、`fw::devicemanager`、`fw::resourcemanager` |
| `app::core` | DataProc、HAL 公共解码和通用工具；不依赖 LVGL 或 PageManager |
| `fw::pagemanager` / `app_page_manager` | 页面池、生命周期与过渡；依赖 LVGL 和日志 |
| `app::dialplate` | 表盘 View、资源、动画与 UI 共用 FocusHighlight；依赖 LVGL、i18n、ResourceManager、核心与 lv_spring |
| `app::spring` | 无堆分配的 float 弹簧解析解；仅依赖 `proj::options`，可无屏测试 |
| `app::lv_spring` | 固定目标曲线和可打断 x/y/w/h 驱动；依赖 `app::spring`、LVGL，落定删除定时器 |
| `app::ui` | App、导航/输入与全部页面 MVP；依赖 core、PageManager、dialplate、lv_spring |
| 平台目标 | 实现 HAL 细设备、显示/输入与入口，链接共享目标 |

父工程提供 `proj::options` 与 `lvgl::lvgl`；没有 LVGL 时仍可构建核心及 `App/tests`。Frameworks 保留各自 CMake 目标和许可，不包含平台分配策略。

## 领域节点与平台设备

| DataProc 节点 | HAL 设备 / 调度 | 状态与命令 |
|---|---|---|
| Power | Power；20 ms | 平台电源状态、待消费导航边沿、Prepare/Cancel/Execute token 与 RequestOn |
| Battery、GNSS | 同名设备；200 ms | 电量/温度/充电、独立有效的平均电流（mA）与定位/卫星/星座值 |
| Clock | Clock；200 ms | 平台运行时钟、独立 RAM 日期；SetDate 校验 2000..2099 和公历日期，不写 HAL |
| Work、Recorder、WiFi | 同名设备；500 ms | 设置与 pending、录制和主控实际录制、Wi-Fi 回报/请求 |
| Version | Board；1000 ms | 固件/硬件/构建/运行时长、产品能力与屏幕亮度 |
| Init | Init；按需 | Begin/Record 保存最近一次结果；类型化 info/poll 查询元数据和轮询，不发布中间态 |
| Settings | Board；初始化读取亮度、命令时写入 | 当前语言与本次运行的屏幕亮度，值变化时发布 |
| Button | 应用线程输入采样 | 去抖、单/双击与 held；单击在松手去抖后立即给出，双击为 Single 后跟 Double；每次 Poll 发布一份动作/电平 |
| PageNavi | 无设备 | 非 UI 请求的八项有界 FIFO；以数值 PageId 和已配置上界校验 |

十个领域节点加 Button/PageNavi，共十二个 provider。轮询失败保留最近成功值，稳定值不重发；命令后立即采样 pending。Status/System/Device 聚合节点、200 ms 兼容重发、SystemService、ModelUtils 与粗快照已删除。日期与初始化类型分别由 DP_Clock、DP_Init 持有。

平台持有九个静态 DeviceObject：Power、Battery、GNSS、Clock、Work、Recorder、WiFi、Board、Init。设备寿命覆盖应用，初始化只标记可用；未知命令、错误方向/尺寸和非零尺寸空指针均拒绝，外部缓冲区按值拷贝，不假设对齐。

HC32 的 BusinessDevice 仅负责细领域采样与协议映射，不注册为设备；选项下标和协议码转换只在此处，写入只经 `State::Request_*`，读取有效请求经 `State::Effective_*`，revision 采样与确认仍属于显示协议。StatusDevice 是 InitSteps/Board 的平台能力及初始化辅助对象，不承担聚合发布。Board 模拟器编译同一实现；Linux 和 Demo 模拟器共用 `Vendor/Linux/Apps/Display/Backends/Demo` 单一模型，RK3506 的真实数据由其他程序提供，接口待定（[决策 7](../docs/decisions.md#7-rk3506-上本项目只负责显示和按键2026-12-22)）。

## 页面与执行时序

Model 继承 DataNode，只订阅所需领域并立即 pull 首值；自有值状态通过 LVGL 9 `lv_subject`/`lv_observer` 通知 View，参数不跨回调保存。Page 负责生命周期、输入转发及同步导航；View 管控件、展示和动画，离页解除 observer 并清理借用对象地址的回调。StatusBar 与 BatteryWarning 自行订阅，App 不再喂状态。StatusBar 保留外观命令入口，无独立 Global 或同名 DataProc provider。

AppNavigator 是 UI 组装对象，其 20 ms LVGL 定时器消费 Power 边沿和 PageNavi 队列，繁忙切页后重试。页面点击仍同步调用 PageManager，以保留导航返回值、拒绝回滚和时序；PageNavi 仅供非 UI 请求。SystemLoading 期间只预加载 Dialplate 与 SaveConfig，每节拍最多新建一页。

SystemDash 与工作/记录设置共用网格：左侧亮度主卡 x=8、y=28、88×77 px，右侧语言和 Wi-Fi 行 x=102、宽 186 px、行高 23 px，y=28/55；底行 y=82，电源 138 px、仅图标返回 42 px（x=246）。主卡用橙色大太阳、亮度标题和五段短线显示当前档位，短线各 10×4 px、间隔 4 px、在卡内 x=11、y=61 居中，亮起 1..5 段对应 20%..100%，其余为暗橙色；点击循环 20%、40%、60%、80%、100%，默认 100%，不写 Flash。焦点顺序为亮度→语言→Wi-Fi→电源→返回；Wi-Fi 始终可见，不可控时置灰并退出焦点链，能力异步变化仅更新原对象状态。入场依次错峰显示主卡和右侧行。Settings 命令的 brightness=0 表示只切换语言并保持亮度；非零必须在 20..100。Board 设备同步校验并设置面板亮度，HC32 先回收显示 DMA 再发送 DCS 0x51，手动设置终止开机渐亮，屏幕复位恢复所选值；SDL 两后端用纹理亮度预览，Linux Demo 仅保留模拟值。

Startup 充电且电池/平均电流有效、电流 ≥ 50 mA 时显示一位小数 W，否则回退两位小数电压；电池无效显示 N/A。功率以本机电压和 BQ40Z50 AverageCurrent（0x0B）计算，不增加面板协议字段，Model 按最终文本去重；详见[待机页充电功率](../docs/battery_charging_power.md)。

亮度百分比在 Board 命令端限定为上述五档，HC32 与 SDL 共用 `HAL_Board.h` 的 CIE 1976 L* 反算表：实机最低档不可读，因此下限取原线性 20% 的 `kBrightnessFloor = 0x33`（Y=51/255=0.2），L* 从 116×cbrt(0.2)−16≈51.84 到 100 等距分为五档，反算 Y=((L*+16)/116)^3 并四舍五入得到 DCS 值 51/83/127/184/255（0x33/0x53/0x7F/0xB8/0xFF）。显示端遇到非五档值取最近档；选择仅存 RAM，启动仍默认 100%。

SystemLoading 的元数据从 Model 经 `dp::Init::info` 读取后交给 View，检查经 `dp::Init::poll` 执行。Logo 动画与完成计时均在 `onViewDidAppear`（页面真正可见）启动，`onViewWillAppear` 只准备黑底与初态；Logo 1300 ms、50 ms 轮询、单步至少 300 ms、结果至少 150 ms、100% 停留 200 ms、Ready 停留 1000 ms 均保留；平台有界超时之外仍有 `kStepLimitMs = 35000` 兜底。失败记录为红色并继续后续步骤，Pending 不写入已完成结果，Begin 清除上次报告。

Startup → SystemLoading 使用 300 ms 的 `FADE_THROUGH`，曲线为 `style::panel_transition_path`：全屏单色遮罩以 OEM Logo 底色（`setFadeThroughColor`）覆盖待机页，期间加载页根隐藏，结束后显示同色底的加载页并删除遮罩，再由 Logo 逐字浮现（背景淡入叠在同色上不可见），全程不经过黑色；页面根不移动、不做整页透明度混合。冷启动首屏由 HC32 显示端口在完整首帧后用 DCS 0x51 渐亮 300 ms（产品开关控制），SDL 两后端用纹理亮度等效，Linux 不处理亮度、页面直接出现。SystemLoading 的静态零件表由 `UI/Resource/tools/oem_build.py` 复用 `split_logo_a8.py` 生成，`UI/Common/LogoReveal` 单动画播放，离页停止，根对象删除时清理。

OEM 配置由 App 层的 `OEM` CMake 缓存变量选择（默认 `singularxyz`），每份 `UI/Resource/oem/<name>/oem.toml` 与源图/字体引用及 `generated/oem_logo.c`、`generated/oem_config.h` 一起提交；构建只消费生成物，不运行 Python，未知目录或缺生成物直接报错并列出可用项。无屏 X1 也执行同一选择校验，不链接图形资源。生成器的 docstring 说明全部字段与 PNG/文字两种命令；PNG 路径只用标准库，文字路径仅通过 `uv run --with pillow` 临时使用 Pillow 与仓库 Oswald TTF。迁移资源保留原 A8 C 输入及 RGK RGB565 原数组，避免往返转换的量化误差。Startup 名称按当前语言取生成头文件，页脚仍经 `TextId::SystemLoadingTitle` 的原语言表位置注入，缺省俄文回退英文；生成时检查实际 Oswald 18/12 的 Unicode cmap，并按 advance、kerning 与 LVGL 舍入计算英俄文字宽度；宽度上限唯一存于 `DeviceNameLayout.h`，UI 与 Python 共读，超宽拒绝生成，Linux 测试对照实际排版宽度与生成器预测值。`colors.text` 同时控制两处文字，默认客户额外使用 `footer_text` 保留旧版 muted 页脚色，其余界面主题不变。四种静态预设为 cascade（旧逐组时间及像素保持）、soft（整体缓出上浮淡入）、sweep（整体淡入后扫光）、wipe（固定零件布局，未显现区底色覆盖加 16 列柔边）；wipe 只在 Logo 包围盒内绘制一个底色矩形和最多 16×Logo 高度的窄列，不增加裁剪对象、整屏图层、像素缓冲或逐字计时器。所有预设复用 LVGL 样式值避免重复 setter，扫光/柔边坐标仅在变化时失效，停留段零刷新。资源工具测试逐客户再生成并逐字节比较；无 Pillow 时文字项明确 SKIP，不作为已验证。

Logo 的 A8 零件以行程编码存入 Flash（格式见 `UI/Resource/tools/logo_rle.py`，按 LVGL 在 RGB565 上混色的 33 级 alpha 保存，终态逐像素不变）。`LogoReveal::create()` 一次解码到 LVGL 内存池，离开加载页即释放；绘制路径与未压缩 A8 相同，每帧没有解码开销。不用 LVGL 内置的压缩图片：图像缓存关闭时它每次绘制都整图解压。内存不足或数据损坏时只跳过 Logo，不影响启动。带噪点的单色 RGB565 源图用 `[logo] monochrome = true` 转 A8；真彩色源图不压缩、直接从 Flash 绘制。

PageManager 拥有已注册页面；导航结果必须显式比较 `PageManager::RES_TYPE::OK`（值为 0）。常规页面使用 350 ms 位移过渡（首页子页为视差推入 `PUSH_LEFT`，覆盖类切屏由 PageManager 临时创建压暗遮罩），开机加载页使用上述 300 ms 纯色过渡，建页耗时不计入动画。`FADE_THROUGH` 复用遮罩，在进入/返回时都由透明渐至不透明，默认黑色，可用 `setFadeThroughColor` 指定，且不受 `setScrimOpa(0)` 影响；只混合单色背景，不创建离屏图层。切换完成后才推进 DidAppear/DidDisappear；销毁管理器、遮罩或页面根均清理过渡，避免残留遮罩或隐藏的进入页。根对象异步删除前清理动画、控件与外部样式引用。双键输入和 SDL 输入各用既有归一化路径，页面成员通过 getter 访问。

所有 DataNode、设备、输入、定时器和 LVGL 操作只在应用线程执行。SystemDash、Dialplate、WorkSettings、RecordConfig 显式启用 `UI/Common/FocusHighlight`：单定时器驱动上层透明边框，控件保留自身背景与普通边框，连续切换保留速度；入场、恢复、语言、尺寸及父容器改变直接对齐（Dialplate 以 `shared_layer` 把覆盖框固定在页面根层，卫星图标与按钮行之间跨容器切换也保速过渡；其余页面覆盖框随控件父容器滚动、裁剪与动画），滚动按真实偏移对齐，按下时覆盖框向内挤压（每边最多 4/3 px）、松开回弹，禁用时隐藏覆盖框，离页停止（并解冻焦点组），卸载解除对象及父容器事件和 observer。覆盖框沿用 250 ms、bounce 0.15，四轴共用一组参数（位置与尺寸分速会让贴边控件切换时越出屏幕），匹配控件圆角；`open()` 把覆盖框展开为不透明面板盖住宿主（不用弹簧：缓入缓出曲线，约 350 ms 盖满即回调），`close()` 用 350 ms 收回并淡出填充，收回途中可再次展开；Dialplate 返回时保留不透明面板，在 DidAppear 注册一次刷新完成通知，待子页卸载、切换结束后的首帧刷新完成立即收回，卸载和首帧耗时不占这 350 ms，离页/卸载取消通知；展开盖满后的静默尾段仍保持不透明；渐变卡片保留原 2 px 底边框以保持填充取样不变。SystemInfos 的整页滚动/收窄单侧边线、StarMap 的无边框整页焦点、Startup 的 hold 进度环保持原绘制。DataBroker 最多注册 32 个外部节点和 32 个独立时钟定时器；Publish/Notify/Pull 同步完成，禁止中断/后台线程直接分发或保存载荷指针。发布时使用地址加注册序号快照，可在回调中解除订阅或删除订阅者，禁止销毁当前发布者或 Broker。

初始化先注入单调毫秒时钟 `DataProc_Init(clock)`，再创建页面；主循环运行平台更新、`App::update()`（即 DataProc_RunLoop）和 `lv_timer_handler()`。销毁先停止导航定时器、销毁页面和组件，再逆序销毁领域节点；Broker 必须比全部节点和定时器存活更久。HC32 的标准 `new` 仍由平台映射到 LVGL 池，Frameworks 不选择分配器。

资源通过 ResourceManager 静态数组模板查找，不动态注册；未知字体返回 LV_FONT_DEFAULT，未知图片返回空指针，ResourcePool 公开接口不变。LVGL 为 9.6.0，RGB565 原生渲染，HC32/Linux 在发送缓冲区交换字节，仅使用 v9 原生 API。

## 验证

`App/tests` 无 LVGL，覆盖框架生命周期、容量、同步边界、计时器、领域发布/命令、Clock 日期与 Init 查询/留存；`tests` 验证 HC32 协议映射、pending/revision、平台时序与 LVGL 池；`App/tests/ui` 的界面测试由 Linux 主机构建提供演示后端并运行，验证页面 MVP、导航/输入、双语布局和截图，新增 `app_startup_power_test` 覆盖功率/电压回退，`app_panel_return_test` 覆盖慢卸载与慢首帧后的完整收回；`app_page_manager_test` 覆盖纯色过渡、配置颜色和销毁清理，`app_system_dash_test` 覆盖亮度档位、网格及 Wi-Fi 焦点。`app_transition_bench` 包含纯色过渡/入口展开/视差推入对比，仅手动执行，不计入 CTest。`uv run --with pillow python3 -B App/tests/ui/oem_presets.py` 用临时客户配置将全部 Linux 测试分别跑在四种预设下，共用一个增量构建目录避免重复编译 LVGL；该脚本不注册进默认 CTest，避免递归调用。构建与检查命令见根 `AGENTS.md`；CMake 层级和自有源码包含规则由 `tests/check_layers.py` 检查，HC32 状态单写者由 `check_state_ownership.py` 检查。
