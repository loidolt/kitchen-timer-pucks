# kt_core: timer state machine and time math.
# Builds as an ESP-IDF component (firmware) or a plain static library (tests, simulator).

set(KT_CORE_SRCS
    src/timer.c
    src/button.c
    src/alarm.c
    src/format.c
    src/chime.c
)

if(ESP_PLATFORM)
    idf_component_register(SRCS ${KT_CORE_SRCS} INCLUDE_DIRS include)
else()
    add_library(kt_core STATIC ${KT_CORE_SRCS})
    target_include_directories(kt_core PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)
    if(NOT APPLE AND NOT WIN32)
        target_link_libraries(kt_core PUBLIC m)
    endif()
    set_target_properties(kt_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(kt_core PRIVATE -Wall -Wextra -Wconversion -Wno-sign-conversion -Werror)
    endif()
endif()
