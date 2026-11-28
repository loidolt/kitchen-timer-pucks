cmake_minimum_required(VERSION 3.16)
project(kt_tests C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../core ${CMAKE_BINARY_DIR}/core)

target_compile_options(kt_core PRIVATE -fsanitize=address,undefined)

add_executable(test_core test_core.c)
target_link_libraries(test_core PRIVATE kt_core)
target_compile_options(test_core PRIVATE -Wall -Wextra -fsanitize=address,undefined)
target_link_options(test_core PRIVATE -fsanitize=address,undefined)

enable_testing()
add_test(NAME core COMMAND test_core)

set(board_dir ${CMAKE_CURRENT_LIST_DIR}/../firmware/components/board)
add_executable(test_board_registers test_board_registers.c
    ${board_dir}/board_pmic.cpp ${board_dir}/board_rtc.c
    ../firmware/components/XPowersLib/src/XPowersLibInterface.cpp)
target_include_directories(test_board_registers PRIVATE board_stubs ${board_dir}/include
    ../core/include ../firmware/components/XPowersLib/src)
target_compile_features(test_board_registers PRIVATE cxx_std_11)
target_compile_options(test_board_registers PRIVATE -fsanitize=address,undefined)
target_link_options(test_board_registers PRIVATE -fsanitize=address,undefined)
add_test(NAME board_registers COMMAND test_board_registers)
