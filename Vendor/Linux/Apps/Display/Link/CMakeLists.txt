# Survey 与面板之间的接口（panel_link.h）、面板线程及其主循环。
find_package(Threads REQUIRED)

# 加锁存储单独成库，不依赖 App 与 LVGL，可单独做多线程检查。
add_library(panel_store STATIC PanelStore.cpp)
add_library(linux::panel_store ALIAS panel_store)
target_include_directories(panel_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(panel_store PUBLIC Threads::Threads)
target_compile_options(panel_store PRIVATE -Wall -Wextra -Werror)

add_library(panel_link STATIC PanelAdapter.cpp PanelLoop.cpp PanelThread.cpp)
add_library(linux::panel_link ALIAS panel_link)
target_include_directories(panel_link PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(panel_link PUBLIC linux::panel_store linux::demo_backend linux::display_runtime)
target_compile_options(panel_link PRIVATE -Wall -Wextra -Werror)
