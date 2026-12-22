# HC32 调试

## 日志

MCU 日志仅在 `CMAKE_BUILD_TYPE=Debug` 时启用；`x1-debug`、`x1pro-debug`、`xbase-debug`（含兼容的 `gcc-debug`）默认 `HC32_LOG_OUTPUT=RTT`、`HC32_LOG_COLOR=ON`。例如：

```sh
cmake --preset x1pro-debug -DHC32_LOG_OUTPUT=UART -DHC32_LOG_COLOR=OFF
cmake --build --preset x1pro-debug
```

`HC32_LOG_OUTPUT` 接受 `RTT`、`UART`、`NONE`，未知值在配置时拒绝；每个产品的构建目录独立保存选项。`NONE` 完全禁用 MCU/App 日志。所有 `*-release`/`gcc-release` 均不编译或链接 EasyLogger、日志端口和 SEGGER RTT；即使指定 RTT/UART，也会打印禁用提示并忽略这两个日志选项。发布版的 `APP_LOG_*` 不求值参数，直接调用 App 日志 API 也不会引入 stdio 格式化；`app_fatal` 仍执行软件复位。

RTT 使用 J-Link RTT Viewer 的通道 0，缓冲满时按 SEGGER 的非阻塞配置丢弃日志。UART 沿用原生 `Peripherals/usart.h/.c` 原有 USART1 配置：**PA12/TX、921600 baud、8N1、无流控**，与 USB 转串口的 RX/GND 相连；原 PA11/RX 不再配置为串口功能，因为日志只有发送。参数集中在 `Platform/Config/board_pins.h` 的 `CONFIG_DEBUG_UART_*`。UART 发送轮询 TX_EMPTY、有界超时，ISR 中直接丢弃，不能作为中断日志通道；EasyLogger/App 日志仅允许主循环调用。

ANSI 等级颜色默认开启：ASSERT 洋红、ERROR 红、WARN 黄、INFO 青、DEBUG 绿、VERBOSE 蓝。使用支持 ANSI 的 RTT Viewer/串口终端查看；不支持 ANSI 时设 `-DHC32_LOG_COLOR=OFF`。HAL 初始化 EasyLogger 后，X1Pro/XBase 的显示初始化先安装平台 sink 与共享 LVGL 回调，`App_Init` 沿用同一 sink；按 DEBUG/INFO/WARN/ERROR 映射等级并保留 App 模块名作为 tag。X1 没有共享 App。

App 默认运行时下限为 DEBUG，可用 `-DHC32_APP_LOG_LEVEL=DEBUG|INFO|WARN|ERROR|OFF` 调整，未知值在配置时拒绝。逐对象、订阅及页面动画已经归入 DEBUG；电源/充电变化仅在值变化时输出 INFO。MCU 的 LVGL 内部保持原有 WARN 下限，防止 TRACE/对象创建消息占满非阻塞 RTT 缓冲；这些消息也统一以 `LVGL` tag 进入 app log，不再经过 `CORE_DEBUG_PRINTF` 丢失等级。全平台构建策略表见 [构建架构](build_architecture.md#4-规则)。Release/`NONE` 仍强制裁剪所有日志实参，使用空 App API 实现，LVGL 日志关闭；不会因新增宏或错误日志恢复 stdio 格式化、EasyLogger 或 RTT 依赖。

## 上板刷写

App 从 `0x8000` 开始，只写 App 区；不要整片擦除，Boot（`0x0`–`0x7FFF`）与尾部的元数据、参数区（`0x7A000` 起）须保留。首次操作一块板子前先备份整片 Flash：

```text
JLinkExe -device HC32F460xE -if SWD -speed 4000 -autoconnect 1
J-Link> savebin backup.bin 0x0 0x80000
J-Link> h
J-Link> loadbin build/x1pro-release/generated/MCU_PRO_3.0.0.bin 0x8000
J-Link> verifybin build/x1pro-release/generated/MCU_PRO_3.0.0.bin 0x8000
J-Link> r
J-Link> g
```

## 复位方式不同，现象不同

以下为 X1Pro 实测（2026-12-22）：

- **J-Link 的 `r`、`g` 或刷写**：约 27 s 后才恢复主控通信，新旧固件相同。可能是 CPU 停住时 PB3 失去驱动，主板断电重启；未测波形。
- **软件复位**（`w4 E000ED0C 05FA0004`）：2.3～3.5 s 恢复通信。测试复位后的恢复行为用这种方式。
- 复位后约 1 s 停留在 Boot，此时 RAM 中仍是复位前的数据，要等 `uwTick` 重新计数后再读取状态。
- 接过调试器后调试使能可能一直保持，故障会停在断点而不是自动复位；验证故障复位前先断电重启。

故障现场的读取方法见[故障记录与复位](product_structure.md#故障记录与复位)。
