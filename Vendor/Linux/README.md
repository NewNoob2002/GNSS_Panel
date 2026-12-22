# Linux 应用

`Vendor/Linux/CMakeLists.txt` 编排两个互不依赖的应用，默认都构建：

| 应用 | 开关 | 说明 |
| --- | --- | --- |
| [`Apps/Display/`](docs/DISPLAY.md) | `LINUX_APP_DISPLAY` | RK3506 屏幕应用 `display_app`：驱动 RM690A0、读取按键、运行共享 `App/`。目前使用演示数据 |
| [`Apps/Survey/`](Apps/Survey/README.md) | `LINUX_APP_SURVEY` | 占位程序，只打印启动信息 |

本项目在 RK3506 上只负责显示和按键；GNSS、网络等业务由其他程序实现，数据接口待业务侧确定，见[决策 7](../../docs/decisions.md#7-rk3506-上本项目只负责显示和按键2026-12-22)。

## 主机构建与测试

```sh
cmake --preset linux-host
cmake --build --preset linux-host
ctest --test-dir build/linux-host --output-on-failure
```

也可用 `./build.py linux-host --test`。交叉编译与上板见[显示应用](docs/DISPLAY.md)。

## 文档

- [显示应用](docs/DISPLAY.md)：代码结构、构建、运行参数、按键、SPI 约束与未验证项。
- [硬件记录](board/rk3506j/HARDWARE.md)：打样板与评估板接线、SPI 实测、设备树遗留问题。
- [SDK 编译环境](docs/BUILD_ENVIRONMENT.md)：Docker 镜像与厂商 SDK 编译。
- `docs/*.pdf`：厂商 SDK 手册与评估板原理图。
- `tools/r0/`：采集旧 X1 Surveyor 协议的脚本，结果见 [R0 采集记录](../../docs/history/rk3506/R0_CAPTURE.md)。
- 迁移过程见[历史记录](../../docs/history/README.md#rk3506)。
