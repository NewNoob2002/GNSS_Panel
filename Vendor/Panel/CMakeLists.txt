# 屏模组自身的参数，HC32 与 Linux 的面板驱动共用；只有数据，不含总线访问。
add_library(panel_rm690a0 INTERFACE)
add_library(panel::rm690a0 ALIAS panel_rm690a0)
target_include_directories(panel_rm690a0 INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
