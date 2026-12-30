# Linux 应用

[`Apps/Display/`](docs/DISPLAY.md) 是 RK3506 屏幕应用 `display_app`：驱动 RM690A0、读取按键、运行共享 `App/`，目前使用演示数据。

本项目在 RK3506 上只负责显示和按键；GNSS、网络、电源等业务由 Survey 实现，面板作为线程并入业务程序 Survey，接口见[业务接入](docs/DISPLAY.md#业务接入)与[决策 9](../../docs/decisions.md#9-rk3506-面板作为线程并入-survey2026-12-30)。

## 主机构建与测试

```sh
cmake --preset linux-host
cmake --build --preset linux-host
ctest --test-dir build/linux-host --output-on-failure
```

也可用 `./build.py linux-host --test`。交叉编译与上板见[显示应用](docs/DISPLAY.md)。

## 文档

- [显示应用](docs/DISPLAY.md)：代码结构、构建、运行参数、按键、SPI 约束与未验证项。
- [面板库 C 接入说明](Apps/Display/Link/package/INTEGRATION.md)：`libpanel_link.a` 单一静态库打包、Makefile 接入、桥接模板与待业务确认清单。
- [硬件记录](board/rk3506j/HARDWARE.md)：打样板与评估板接线、SPI 实测、设备树遗留问题。
- [SDK 编译环境](docs/BUILD_ENVIRONMENT.md)：Docker 镜像与厂商 SDK 编译。
- `docs/*.pdf`：厂商 SDK 手册与评估板原理图。
- `tools/r0/`：采集旧 X1 Surveyor 协议的脚本，结果见 [R0 采集记录](../../docs/history/rk3506/R0_CAPTURE.md)。
- 迁移过程见[历史记录](../../docs/history/README.md#rk3506)。
