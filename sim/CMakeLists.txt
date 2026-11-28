cmake_minimum_required(VERSION 3.16)
project(puck_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

include(FetchContent)

# Same LVGL release the firmware resolves (lvgl/lvgl 9.6.0 on the Espressif registry).
set(LV_BUILD_CONF_PATH ${CMAKE_CURRENT_LIST_DIR}/lv_conf.h CACHE PATH "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_SDL ON CACHE BOOL "" FORCE)
set(LV_BUILD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lvgl
    GIT_REPOSITORY https://github.com/lvgl/lvgl.git
    GIT_TAG v9.6.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(lvgl)

find_package(SDL2 REQUIRED)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../core ${CMAKE_BINARY_DIR}/core)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../ui ${CMAKE_BINARY_DIR}/ui)

add_executable(puck_sim
    main.c
    hal_sim.c
    headless.c
)
target_include_directories(puck_sim PRIVATE ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(puck_sim PRIVATE puck_ui kt_core lvgl SDL2::SDL2 m)
target_compile_options(puck_sim PRIVATE -Wall -Wextra)

# UI-level regression: scripted end-to-end flow (ctest --test-dir build/sim)
enable_testing()
add_test(NAME ui_smoke
    COMMAND puck_sim --headless --fresh --state ${CMAKE_BINARY_DIR}/test_state
            --script ${CMAKE_CURRENT_LIST_DIR}/scripts/smoke.txt
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

add_test(NAME recovery
    COMMAND puck_sim --headless --fresh --state ${CMAKE_BINARY_DIR}/recovery_state
            --script ${CMAKE_CURRENT_LIST_DIR}/scripts/recovery.txt
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
