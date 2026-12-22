include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../targets.cmake")
set(APP_UI_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}")

#[[编译一个界面测试程序；ARGN 为链接目标。]]
function(_app_ui_executable name)
    add_executable(${name} "${APP_UI_TEST_DIR}/${name}.cpp")
    target_link_libraries(${name} PRIVATE ${ARGN})
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -UNDEBUG)
endfunction()

#[[页面管理器回归，只依赖 LVGL 与 fw::pagemanager；HC32 与 Linux 的 LVGL 配置各跑一次。]]
function(app_add_page_manager_test name)
    add_executable(${name} "${APP_UI_TEST_DIR}/app_page_manager_test.cpp")
    target_link_libraries(${name} PRIVATE fw::pagemanager)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

#[[注册共享应用的全部界面测试。backend 是提供演示设备与 DemoStatus.h 的目标；产物留在调用方的构建目录。]]
function(app_add_ui_tests backend)
    # 编译未注册的 MVP 页面模板，避免接口随框架变更失效。
    add_subdirectory("${APP_UI_TEST_DIR}/../../UI/_Template" app_page_template)

    # 只用 App 自身目标的测试
    _app_ui_executable(lvgl_log_test app::ui)
    add_test(NAME lvgl_log COMMAND lvgl_log_test)
    _app_ui_executable(app_logo_reveal_test app::ui)
    target_compile_definitions(app_logo_reveal_test PRIVATE LOGO_REFERENCE_FILE="${APP_OEM_DIR}/logo.c")
    add_test(NAME app_logo_reveal COMMAND app_logo_reveal_test)
    _app_ui_executable(app_spring_test app::ui)
    add_test(NAME app_spring COMMAND app_spring_test)
    _app_ui_executable(app_dialplate_preview app::dialplate)
    add_test(NAME app_dialplate_preview COMMAND app_dialplate_preview)
    # 平台决定的电源流程，使用测试细设备（不链接演示后端）。
    _app_ui_executable(app_platform_test app::ui app::hal_test_checks)
    add_test(NAME app_platform COMMAND app_platform_test)

    # 用演示后端驱动完整页面的测试
    foreach(name app_navigation_preview app_status_test app_system_dash_test)
        _app_ui_executable(${name} ${backend} app::hal_test_checks)
    endforeach()
    foreach(name app_panel_return_test app_focus_preview app_focus_rollout_preview app_deferred_navigation_test
            app_startup_power_test app_mvp_test)
        _app_ui_executable(${name} ${backend})
    endforeach()
    add_test(NAME app_navigation_preview COMMAND app_navigation_preview)
    add_test(NAME app_status COMMAND app_status_test)
    add_test(NAME app_system_dash COMMAND app_system_dash_test "${CMAKE_CURRENT_BINARY_DIR}/system-dash-pages")
    add_test(NAME app_panel_return COMMAND app_panel_return_test)
    add_test(NAME app_focus_preview COMMAND app_focus_preview)
    add_test(NAME app_focus_rapid COMMAND app_focus_preview "${CMAKE_CURRENT_BINARY_DIR}/spring-rapid-frames" rapid)
    foreach(page SystemDash Dialplate WorkSettings RecordConfig)
        foreach(mode normal rapid)
            add_test(NAME focus_${page}_${mode}
                COMMAND app_focus_rollout_preview "${CMAKE_CURRENT_BINARY_DIR}/focus-${page}-${mode}" ${page} ${mode} en)
        endforeach()
    endforeach()
    add_test(NAME app_deferred_navigation COMMAND app_deferred_navigation_test)
    add_test(NAME app_startup_power COMMAND app_startup_power_test "${CMAKE_BINARY_DIR}/shots")
    add_test(NAME app_mvp COMMAND app_mvp_test)

    # 切屏渲染基准只用于同机相对比较，不注册为测试；按发布口径编译，保留 NDEBUG。
    add_executable(app_transition_bench "${APP_UI_TEST_DIR}/app_transition_bench.cpp")
    target_link_libraries(app_transition_bench PRIVATE ${backend})
    target_compile_options(app_transition_bench PRIVATE -Wall -Wextra -Werror)
endfunction()
