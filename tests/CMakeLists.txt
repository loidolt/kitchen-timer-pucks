cmake_minimum_required(VERSION 3.16)
project(kt_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../core ${CMAKE_BINARY_DIR}/core)

add_executable(test_core test_core.c)
target_link_libraries(test_core PRIVATE kt_core)
target_compile_options(test_core PRIVATE -Wall -Wextra -fsanitize=address,undefined)
target_link_options(test_core PRIVATE -fsanitize=address,undefined)

enable_testing()
add_test(NAME core COMMAND test_core)
