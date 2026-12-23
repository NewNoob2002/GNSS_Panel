# 引脚描述由屏幕与按键驱动共用，两者互不依赖。
add_library(linux_gpio STATIC linux_gpio.c)
add_library(linux::gpio ALIAS linux_gpio)
target_include_directories(linux_gpio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linux_gpio PUBLIC proj::options)

add_library(linux_display_io STATIC linux_display.c)
add_library(linux::display_io ALIAS linux_display_io)
target_include_directories(linux_display_io PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linux_display_io PUBLIC linux::rm690a0 linux::gpio proj::options)

add_library(linux_button STATIC linux_button.c linux_gpio_button.c)
add_library(linux::button ALIAS linux_button)
target_include_directories(linux_button PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(linux_button PUBLIC linux::gpio proj::options)
