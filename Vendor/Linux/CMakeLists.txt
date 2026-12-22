cmake_minimum_required(VERSION 3.16)
project(linux_apps LANGUAGES C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." REALPATH)
enable_testing()

add_subdirectory(Apps/Display)
