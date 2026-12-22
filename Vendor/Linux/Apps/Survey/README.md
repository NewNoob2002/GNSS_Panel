# Survey 逻辑与数据处理应用

占位程序：启动时打印信息并正常退出，由 CTest 的 `survey_smoke` 覆盖。只依赖标准库，不链接 LVGL、共享 `App/`、`Frameworks/` 或 `Apps/Display/`。

它原计划复刻旧 X1（EG25-G）的 Survey 业务。RK3506 的业务改由其他程序实现后（[决策 7](../../../../docs/decisions.md#7-rk3506-上本项目只负责显示和按键2026-12-22)），这里没有后续开发计划，是否保留待定。

在仓库根目录独立构建并运行：

```sh
cmake -S Vendor/Linux -B build/linux-survey -DLINUX_APP_DISPLAY=OFF
cmake --build build/linux-survey -j
ctest --test-dir build/linux-survey --output-on-failure
build/linux-survey/Apps/Survey/survey_app
```

入口采用 C++98，避免将显示应用的 C++17 要求带给 EG25-G 的旧工具链。
