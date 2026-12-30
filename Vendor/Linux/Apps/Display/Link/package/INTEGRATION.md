# RK3506 面板库接入说明（C 业务工程）

本文说明如何将前面板静态库交付包接入纯 C17 / Makefile 业务工程（面板作为进程内线程运行）。

## 1. 交付包内容

| 文件 | 用途 |
| --- | --- |
| `include/panel_link.h` | 唯一需要包含的面板 C 接口头文件 |
| `lib/libpanel_link.a` | 已合并 `panel_link` 及其全部静态/对象依赖的单一静态库 |
| `panel_bridge.h` / `panel_bridge.c` | 业务数据上报与请求处理模板（需按源码核对标记项） |
| `example/Makefile` / `example/main.c` | 独立链接与运行验证示例 |
| `BUILD_INFO.txt` | 本次打包的提交号、编译器、编译参数、成员数与依赖清单 |

## 2. 工具链注意事项

- 正式交付库必须使用业务同套 **Buildroot GCC 12.4** 工具链（以及相同 ABI/浮点参数）重新编译打包。
- 本库内部包含 C++17 代码，最终链接必须使用 C++ 驱动（`$(CXX)`）；用更新版本 GCC 编译的静态库可能依赖高于板端 `libstdc++ 6.0.30`（`GLIBCXX_3.4.30`）或 `glibc 2.38` 的符号，导致板端无法启动。
- 若交叉工具链 sysroot 的 Linux 内核头文件低于 5.10（例如 Arm GNU Toolchain 12.3.rel1 试用环境自带 4.20.13 头文件），编译 `linux_gpio_button.c` 会缺少 `gpio_v2_*` 定义，可在试用环境中通过 `--flags "... -isystem <uapi_gpio_dir>"` 临时提供 Linux 5.10+ 的 `<linux/gpio.h>`；Buildroot GCC 12.4（RK3506 Linux 6.1 内核头文件）不受影响。
- GCC 12.x（12.3/12.4）在 `-O3 -Wall -Wextra -Werror` 下对 `App/UI/SystemInfos/SystemInfosView.cpp:439` 会触发 `stringop-overread` 误报；打包脚本已默认仅在打包构建中对 CXX 追加 `-Wno-stringop-overread`，无需手工传参。
- 打包命令示例（在面板仓库根目录执行）：

```sh
python3 Vendor/Linux/Apps/Display/Link/package/package_panel_link.py \
  --toolchain-file <Buildroot>/host/share/buildroot/toolchainfile.cmake \
  --flags "-march=armv7-a+neon-vfpv4 -mfloat-abi=hard" \
  --out /tmp/panel_link_pkg
```

也可改用 `--toolchain-prefix /path/to/arm-linux-gnueabihf-`。

- 脚本不会删除任何已存在的内容：`--out` 必须是新的或空目录，同名 `.tar.gz` 已存在、输出目录是符号链接、输出目录等于或包含构建目录时都会拒绝并以非零退出。重复打包请换一个输出目录，或先自行清理。

## 3. Makefile 修改

1. 业务 C 源码仍用 `$(CC)` 编译，加入 `-I<交付包>/include`。
2. 最终链接改用 `$(CXX)`（不要再直接用 `$(CC)` 链接）：

```make
PANEL_DIR := <交付包路径>
CFLAGS    += -I$(PANEL_DIR)/include
LDFLAGS   +=
LDLIBS    += $(PANEL_DIR)/lib/libpanel_link.a -lpthread -lm

$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)
```

`libpanel_link.a` 为单一归档且 `PanelLoop` 显式引用 `hal::manager()`，无需 `--whole-archive` 或调整多个库的顺序。

## 4. 在 `main` 中接入顺序

1. 完成共享内存、配置与 **GPIO 初始化**（业务会通过 sysfs 导出 GPIO54 电源键）。
2. 调用 `panel_bridge_start()`：其内部会先以 `panel_get_request()` 当前 `seq` 为基线（防止面板停止后重启时重放旧请求），并在调用 `panel_start()` **之前**上报电源状态与各域数据（避免首屏闪现无数据）；若 `panel_start()` 返回非 0，记录日志后业务**继续无面板运行**。
3. 在主循环（约 100 ms 一轮）调用 `panel_bridge_poll()`。
4. 进程退出前调用 `panel_bridge_stop()`。

按键输入由 `panel_bridge.h` 的宏 `PANEL_BRIDGE_INPUT` 指定，当前默认 `"sysfs:54,GPIO1_C7"`；后续设备树启用 `gpio-keys` 后直接改为 `"/dev/input/eventN"`。

## 5. 请求与回复规则

- 面板通过 `panel_get_request()` 抛出操作，`seq[which]` 变化即新请求；每个请求处理完成后调用 `panel_ack(which, seq, result)`。
- **成功时先调用 `panel_set_*()` 上报新值再 `panel_ack(..., 0)`**，避免屏上闪回旧值；失败返回非 0。
- **关机请求**：须先上报 `PANEL_POWER_SHUTTING`，再执行 `ENTRY_SHUTDOWN_OP`（41）；若 `SetMonitorOperate` 返回非 0，须恢复上报 `PANEL_POWER_ON` 并回复非 0。
- **`panel_ack(..., 0)` 的含义**：旧业务 `SetMonitorOperate` 恒返回 0 且立即置 `OperateState = OP_EXE(2)`，因此 `ack 0` 仅代表**业务已受理该请求**，不代表底层硬件操作已执行完成。
- **不得把未生效的值回复为成功**：请求里业务无法写入或尚未确认写法的字段（当前为工作配置的信道、录制间隔的“不限”），模板按失败回复（`-EOPNOTSUPP`），并且不做部分写入。
- **禁止阻塞**：不要在面板回调或持锁期间执行耗时操作；`SetMonitorOperate` 前若 `GetMonitorOperateState() == OP_EXE(2)`，本轮直接返回，下一轮再试。
- 约 16 s 未回复，面板自动按失败处理并恢复业务上报值。

## 6. 待业务确认清单

以下项目来自旧二进制分析，均在 `panel_bridge.c` 中以“待业务确认”标注，接入前请逐项核对：

1. **头文件与类型**：业务实际头文件名称及 `RecFileConfig`、`RadioConfig`、`WlanConfig`、`Ntrip*`、`GGAInfo` 完整定义。
2. **电池域**：`SM_MON_BATTERY_EQ`（id 30）与 `SM_MON_TEMPERATURE`（id 1）有效范围（当前 `eq == 0` 视为尚未读取而上报无效，若需显示真实 0% 须提供有效标志）；`MP2762Info.batt_voltage`（mV）是否为当前电池电压来源；`PowerSupply`（id 31）与 `ChargeState`（id 36）枚举含义；电池平均电流来源与正负号定义。
3. **电源与关机**：`GetMonitorPara(34)` 与旧代码 `SetMonitorPara(32)` 写 `PowerOff` 的差异；上电后是直接上报 `PANEL_POWER_ON` 还是等待长按开机；`ENTRY_RESTART_OP`（40）是否确实需要同时触发 `GNSS_OEMFreset`。
4. **GNSS 域**：`fix_status` 是否与 `0/1/4/5` 一致（含 DGPS=2）；`latitude/longitude` 是否已是带符号十进制度；屏显用海拔（`altitude`）还是椭球高（`altitude + undulation`）；跟踪星数与各星座卫星数来源。
5. **工作模式与电台/NTRIP**：`WorkMode`（id 23）编码、`RadioConfig.mode`（偏移 10）编码是否与 HC32 编码 `1/2/4/5/9/10/13/16` 一致（旧写入代码未改 `protocol` 偏移 11 与 `channel` 偏移 9；信道写入方式确认前，请求信道与现值不同即整体拒绝并回复 `-EOPNOTSUPP`，确认后可改为写入 `channel`）；NTRIP 服务开关已按旧代码 `1af64` 对齐到 `ServerDSPara.Switch.Enable`（偏移 156，id 50；id 49 仅含前 156 字节 `CtrlPara`），请确认业务现行含义；`ENTRY_X1PRO_MODE_OP`（80）与 `ENTRY_WMODE_OP`（12）的实际分工（反汇编中 80 落入 default 分支）。
6. **录制域**：是否固定使用 `RecConf[0]`（id 40）；`FileType`（1 XYZ / 2 RINEX）编码；`RecFreeSpace` 单位（MB 还是 GB）；`RecInterval` “不限”对应的浮点值（确认前，请求“不限”而现值不是“不限”时回复 `-EOPNOTSUPP`，不做部分写入）；录制启停已按旧代码 `1ada8..1adcc` 对齐为 `ENTRY_REC1_OP`（27）→ `SetReceiverRecUsrState` → `SetMonitorPara(19)`，请确认与 `ENTRY_REC1_STATE_OP`（42）的差异及 `DSParaUpdate` 是否必需。
7. **Wi-Fi 域**：是否允许屏上开关；`WlanConfig.mode` 极性（AP/STA）。
8. **时钟域**：时间来源（GGA/ZDA UTC 或系统时间）与时区换算规则。
