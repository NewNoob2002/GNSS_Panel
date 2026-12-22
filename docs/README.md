# 文档索引

现行文档随代码更新；与代码不一致时以代码为准，并在同一次改动中修正文档。[历史记录](history/README.md)只反映当时的状态，不再更新。

| 想了解 | 文档 |
| --- | --- |
| 项目概览、构建命令 | [readme](../readme.md) |
| 为什么这样设计 | [架构决策](decisions.md) |
| 三款 HC32 产品的差异、状态归属、故障复位、产品行为约定、Flash 容量 | [多产品工程结构](product_structure.md) |
| CMake 分层规则、日志策略、合并前门禁 | [构建架构](build_architecture.md) |
| 共享应用：领域节点、设备契约、页面时序 | [共享应用架构](../App/ARCHITECTURE.md) |
| 页面布局、动画、截图重新生成 | [页面结构与视觉规则](ui_style_and_page_review.md) |
| 待机页充电功率 | [battery_charging_power](battery_charging_power.md) |
| HC32 日志、上板刷写与复位注意事项 | [HC32 调试](hc32_debugging.md) |
| RK3506 屏幕应用：构建、运行、按键、SPI 约束 | [Linux 应用](../Vendor/Linux/README.md)、[显示应用](../Vendor/Linux/docs/DISPLAY.md) |
| RK3506 接线、SPI 实测与参数依据 | [硬件记录](../Vendor/Linux/board/rk3506j/HARDWARE.md) |
| 模拟器 | [Simulator](../Vendor/Simulator/AGENTS.md) |
| 第三方代码与资源来源 | [App/SOURCE](../App/SOURCE.md) |
| 版本变化 | [发布说明](release_notes.md) |

`tests/check_docs.py`（CTest `docs`）检查全部文档的相对链接与锚点。
