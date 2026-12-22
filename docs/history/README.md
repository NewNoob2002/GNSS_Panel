# 历史记录

这些文档记录当时的调研、计划与验收，**不再更新**。其中的版本号、测试数量、命令、目录与“当前”“下一步”都指写作时的状态。现状见[文档索引](../README.md)，设计理由见[架构决策](../decisions.md)。

## HC32 与共享应用

| 文档 | 内容 |
| --- | --- |
| [firmware_reliability](firmware_reliability.md) | LVGL 9 迁移前的通信、内存、电源可靠性修复与 X1Pro 上板记录 |
| [migration_plan](migration_plan.md) | X-TRACK 布局、去 Arduino、LVGL 9 迁移的任务与验收 |
| [lvgl9_migration](lvgl9_migration.md) | LVGL 8 → 9 的 API、资源与内存调研 |
| [app_architecture_review](app_architecture_review.md) | 应用架构对照 X-TRACK 的复审与重构过程 |

## RK3506

| 文档 | 内容 |
| --- | --- |
| [PROJECT_PLAN](rk3506/PROJECT_PLAN.md) | 迁移计划与 P0–P6 阶段划分 |
| [HC32_MIGRATION](rk3506/HC32_MIGRATION.md) | 从旧 HC32 工程提取的屏参数、初始化表与业务接口 |
| [P1_HARDWARE](rk3506/P1_HARDWARE.md) | 评估板接线、pinmux 与设备树冲突核查 |
| [P2_BASELINE](rk3506/P2_BASELINE.md) | SDK、模拟器与 LVGL 构建基线 |
| [P3_DISPLAY](rk3506/P3_DISPLAY.md) | 评估板点亮过程与 benchmark |
| [P4_APPLICATION](rk3506/P4_APPLICATION.md) | 页面与按键迁移、评估板验收 |
| [UI_PAGES_OPTIMIZATION_PLAN](rk3506/UI_PAGES_OPTIMIZATION_PLAN.md) | 页面拆分与两键交互改造 |
| [P5_BUSINESS_DESIGN](rk3506/P5_BUSINESS_DESIGN.md) | 业务守护进程方案，**已作废**，见[决策 7](../decisions.md#7-rk3506-上本项目只负责显示和按键2026-12-22) |
| [R0_CAPTURE](rk3506/R0_CAPTURE.md) | 旧 X1 Surveyor 的协议实测，可供业务开发参考 |
