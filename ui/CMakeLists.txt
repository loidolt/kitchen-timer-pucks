# puck_ui: app controller + screen. Depends on kt_core, LVGL and hal.h only.
# Builds as an ESP-IDF component (firmware) or a static library (simulator).

set(PUCK_UI_SRCS
    src/app.c
    src/ui_bigtype.c
    fonts/kt_digits_168.c
    fonts/kt_digits_150.c
    fonts/kt_digits_56.c
    fonts/kt_text_34.c
    fonts/kt_text_26.c
    fonts/kt_text_22.c
)

if(ESP_PLATFORM)
    idf_component_register(
        SRCS ${PUCK_UI_SRCS}
        INCLUDE_DIRS include ../hal/include
        REQUIRES core lvgl__lvgl
    )
else()
    add_library(puck_ui STATIC ${PUCK_UI_SRCS})
    target_include_directories(puck_ui PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}/include
        ${CMAKE_CURRENT_LIST_DIR}/../hal/include
    )
    target_link_libraries(puck_ui PUBLIC kt_core lvgl)
    target_compile_options(puck_ui PRIVATE -Wall -Wextra)
endif()
