# 共享应用的界面测试由 App/tests/ui 维护，这里提供演示后端并运行；其余为本平台自身的测试。
include(${SHARED_APP_DIR}/tests/ui/targets.cmake)
app_add_core_test(app_core_test)
app_add_page_manager_test(app_page_manager_test)
app_add_ui_tests(linux::demo_backend)

add_executable(host_log_test host_log_test.cpp)
target_link_libraries(host_log_test PRIVATE host::log)
target_compile_definitions(host_log_test PRIVATE APP_LOG_BUILD_DEBUG=$<IF:$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>,$<CONFIG:MinSizeRel>>,0,1>)
target_compile_options(host_log_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME host_log COMMAND host_log_test)

add_executable(hal_devices_test hal_devices_test.cpp)
target_link_libraries(hal_devices_test PRIVATE linux::demo_backend app::hal_test_checks)
target_compile_options(hal_devices_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME hal_devices COMMAND hal_devices_test)

add_executable(panel_service_test panel_service_test.cpp)
target_link_libraries(panel_service_test PRIVATE linux::demo_backend linux::panel_service)
target_compile_options(panel_service_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME panel_service COMMAND panel_service_test)

foreach(name panel_adapter_test panel_thread_test)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE linux::panel_link)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror -UNDEBUG)
endforeach()
target_link_libraries(panel_adapter_test PRIVATE app::hal_test_checks)
target_link_options(panel_thread_test PRIVATE
    -Wl,--wrap=open,--wrap=open64
    -Wl,--wrap=linux_display_open_pins,--wrap=linux_display_close
    -Wl,--wrap=rm_init,--wrap=rm_write,--wrap=rm_set_brightness
    -Wl,--wrap=getopt_long
)
add_test(NAME panel_adapter COMMAND panel_adapter_test)
add_test(NAME panel_thread COMMAND panel_thread_test)

add_executable(panel_link_c_test panel_link_c_test.c)
target_link_libraries(panel_link_c_test PRIVATE linux::panel_link)
target_compile_options(panel_link_c_test PRIVATE -Wall -Wextra -Wpedantic -Werror)
add_test(NAME panel_link_c COMMAND panel_link_c_test)

# 业务交付模板编译与打包链接检查（用时短，不重复执行完整构建）。
set(PANEL_LINK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Link")
set(PANEL_PACKAGE_DIR "${PANEL_LINK_DIR}/package")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/.cmake/api/v1/query")
file(TOUCH "${CMAKE_BINARY_DIR}/.cmake/api/v1/query/codemodel-v2")
add_test(
    NAME panel_bridge_compile
    COMMAND "${CMAKE_C_COMPILER}" -std=gnu17 -Wall -Wextra -Werror
            -DPANEL_BRIDGE_USE_REPO_STUB
            -I "${PANEL_LINK_DIR}" -I "${PANEL_PACKAGE_DIR}/stub"
            -c "${PANEL_PACKAGE_DIR}/panel_bridge.c"
            -o "${CMAKE_CURRENT_BINARY_DIR}/panel_bridge.o"
)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    set(PANEL_BRIDGE_TEST_PY "import subprocess, sys; subprocess.check_call([sys.argv[1], '-std=gnu17', '-Wall', '-Wextra', '-Werror', '-DPANEL_BRIDGE_USE_REPO_STUB', '-I', sys.argv[2], '-I', sys.argv[3], '-I', sys.argv[4], sys.argv[5], sys.argv[6], '-lm', '-o', sys.argv[7]]); subprocess.check_call([sys.argv[7]])")
    add_test(
        NAME panel_bridge_test
        COMMAND "${Python3_EXECUTABLE}" -c "${PANEL_BRIDGE_TEST_PY}"
                "${CMAKE_C_COMPILER}"
                "${PANEL_LINK_DIR}"
                "${PANEL_PACKAGE_DIR}"
                "${PANEL_PACKAGE_DIR}/stub"
                "${PANEL_PACKAGE_DIR}/panel_bridge.c"
                "${CMAKE_CURRENT_SOURCE_DIR}/panel_bridge_test.c"
                "${CMAKE_CURRENT_BINARY_DIR}/panel_bridge_test_bin"
    )
    # 输出目录必须是新的或空的：每次用临时目录，重复运行 ctest 不会因目录已存在而被拒绝。
    set(PANEL_PACKAGE_CHECK_PY "import shutil, subprocess, sys, tempfile
out = tempfile.mkdtemp(prefix='panel_pkg_')
try:
    subprocess.check_call([sys.argv[1], sys.argv[2], '--from-build', sys.argv[3], '--no-reconfigure', '--no-tar', '--ar', sys.argv[4], '--out', out])
    make = shutil.which('make') or sys.exit('make not found')
    subprocess.check_call([make, '-C', out + '/example', 'CC=' + sys.argv[5], 'CXX=' + sys.argv[6], 'clean', 'all'])
finally:
    shutil.rmtree(out, ignore_errors=True)")
    add_test(
        NAME panel_package_link
        COMMAND "${Python3_EXECUTABLE}" -c "${PANEL_PACKAGE_CHECK_PY}"
                "${Python3_EXECUTABLE}"
                "${PANEL_PACKAGE_DIR}/package_panel_link.py"
                "${CMAKE_BINARY_DIR}"
                "${CMAKE_AR}"
                "${CMAKE_C_COMPILER}"
                "${CMAKE_CXX_COMPILER}"
    )
    add_test(
        NAME panel_package_guard
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/panel_package_test.py"
                "${PANEL_PACKAGE_DIR}/package_panel_link.py"
    )
endif()

add_executable(display_protocol_test display_protocol_test.c)
target_link_libraries(display_protocol_test PRIVATE linux::display)
target_compile_options(display_protocol_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME display_protocol COMMAND display_protocol_test)

add_executable(linux_display_test linux_display_test.c)
target_link_libraries(linux_display_test PRIVATE linux::display_io)
target_compile_options(linux_display_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_options(linux_display_test PRIVATE
    -Wl,--wrap=open,--wrap=open64,--wrap=close,--wrap=ioctl,--wrap=flock,--wrap=nanosleep
    -Wl,--wrap=__ioctl_time64,--wrap=__nanosleep64
)
add_test(NAME linux_display COMMAND linux_display_test)

add_executable(linux_gpio_test linux_gpio_test.c)
target_link_libraries(linux_gpio_test PRIVATE linux::gpio)
target_compile_options(linux_gpio_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME linux_gpio COMMAND linux_gpio_test)

add_executable(display_runtime_test display_runtime_test.cpp)
target_link_libraries(display_runtime_test PRIVATE linux::display_runtime)
target_compile_options(display_runtime_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
add_test(NAME display_runtime COMMAND display_runtime_test)

add_executable(display_session_test display_session_test.cpp)
target_link_libraries(display_session_test PRIVATE linux::display_runtime)
target_compile_options(display_session_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
target_link_options(display_session_test PRIVATE
    -Wl,--wrap=linux_display_open_pins,--wrap=linux_display_close
    -Wl,--wrap=rm_init,--wrap=rm_write,--wrap=rm_set_brightness,--wrap=rm_sleep,--wrap=rm_wake
    -Wl,--wrap=clock_gettime,--wrap=__clock_gettime64
)
add_test(NAME display_session COMMAND display_session_test)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(linux_button_test linux_button_test.c)
    target_link_libraries(linux_button_test PRIVATE linux::button)
    target_compile_options(linux_button_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    add_test(NAME linux_button COMMAND linux_button_test)

    add_executable(key_input_test key_input_test.cpp)
    target_link_libraries(key_input_test PRIVATE linux::display_runtime)
    target_compile_options(key_input_test PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    target_link_options(key_input_test PRIVATE
        -Wl,--wrap=open,--wrap=open64,--wrap=ioctl,--wrap=__ioctl_time64)
    add_test(NAME key_input COMMAND key_input_test)
endif()
