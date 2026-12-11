cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/../components
    ${CMAKE_CURRENT_LIST_DIR}/../../core
    ${CMAKE_CURRENT_LIST_DIR}/../../ui
)
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../sdkconfig.common;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Hardware-test switches, off by default. They stay in the CMake cache once given, so turn
# them off again with =0:
#   idf.py -DKT_TEST_MUTE=1 build     no sound at all (quiet testing; never ship this)
#   idf.py -DKT_TOUCH_DEBUG=1 build   log every touch (raw and mapped) and button outcome
if(KT_TEST_MUTE)
    idf_build_set_property(COMPILE_DEFINITIONS "KT_TEST_MUTE=1" APPEND)
endif()
if(KT_TOUCH_DEBUG)
    idf_build_set_property(COMPILE_DEFINITIONS "KT_TOUCH_DEBUG=1" APPEND)
endif()

project(puck)
