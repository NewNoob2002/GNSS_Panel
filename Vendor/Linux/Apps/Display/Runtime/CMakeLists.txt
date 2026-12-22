# 三个屏幕程序（display_app、display_test、lvgl_demo）共用的命令行、显示会话与事件等待。
# 不依赖 App 与日志，benchmark 构建也能直接使用。
add_library(display_runtime STATIC Options.cpp DisplaySession.cpp EventWaiter.cpp)
add_library(linux::display_runtime ALIAS display_runtime)
target_include_directories(display_runtime PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(display_runtime PUBLIC linux::display linux::display_io lvgl::lvgl proj::options)
target_compile_options(display_runtime PRIVATE -Wall -Wextra -Werror)
