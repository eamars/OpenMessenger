# Sources by role (AGENTS.md): app wiring, shared helpers, services (no UI), the UI, test and diagnostic tools. The
# board's bring-up is components/board, shared with Doom's firmware (ADR-004)
file(GLOB_RECURSE SRC_FILES "*.c")  # a new file needs `idf.py reconfigure`
set(MAIN_INCLUDE_DIRS app common services ui tools)

set(ALL_DEPS
    freertos
    esp_driver_gpio
    esp_driver_spi
    esp_driver_uart
    vfs
    nvs_flash
    esp_partition
    esp_rom
    heap
    esp_timer
    esp_app_format
    app_update
    espcoredump
    esp_wifi
    esp_netif
    esp_event
    esp_http_server
    lwip
)

idf_component_register(
    SRCS ${SRC_FILES}
    INCLUDE_DIRS ${MAIN_INCLUDE_DIRS}
    REQUIRES ${ALL_DEPS} board mini12864 menu12864
    # Claude-chan, read as text at the start (ui/figure.c): one bit (the test screen) and grey (the hello); the
    # mock-ups read the same files
    EMBED_TXTFILES "../fonts/claude_chan.txt" "../fonts/claude_chan_grey.txt")

# The screen's two fonts, made from the BDF files the mock-ups read (scripts/bdf2font.py, ADR-001)
idf_build_get_property(python PYTHON)
set(FONT_DIR "${CMAKE_CURRENT_LIST_DIR}/../fonts")
set(FONT_TOOL "${CMAKE_CURRENT_LIST_DIR}/../scripts/bdf2font.py")
set(FONT_BODY_BDF "${FONT_DIR}/fusion-pixel-12px-proportional-zh_hans.bdf")
set(FONT_SMALL_BDF "${FONT_DIR}/fusion-pixel-10px-proportional-zh_hans.bdf")
set(FONT_BODY_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_body.bin")
set(FONT_SMALL_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_small.bin")
add_custom_command(OUTPUT "${FONT_BODY_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_BODY_BDF}" "${FONT_BODY_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_BODY_BDF}" VERBATIM)
add_custom_command(OUTPUT "${FONT_SMALL_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_SMALL_BDF}" "${FONT_SMALL_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_SMALL_BDF}" VERBATIM)
# The menu's two, OpenTrickler's Helvetica (ADR-002)
set(FONT_MENU_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_menu.bin")
set(FONT_MENU_BOLD_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_menu_bold.bin")
add_custom_command(OUTPUT "${FONT_MENU_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_DIR}/helvR08.bdf" "${FONT_MENU_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_DIR}/helvR08.bdf" VERBATIM)
add_custom_command(OUTPUT "${FONT_MENU_BOLD_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_DIR}/helvB08.bdf" "${FONT_MENU_BOLD_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_DIR}/helvB08.bdf" VERBATIM)
add_custom_target(screen_fonts DEPENDS "${FONT_BODY_BIN}" "${FONT_SMALL_BIN}" "${FONT_MENU_BIN}" "${FONT_MENU_BOLD_BIN}")
target_add_binary_data(${COMPONENT_LIB} "${FONT_BODY_BIN}" BINARY DEPENDS screen_fonts)
target_add_binary_data(${COMPONENT_LIB} "${FONT_SMALL_BIN}" BINARY DEPENDS screen_fonts)
target_add_binary_data(${COMPONENT_LIB} "${FONT_MENU_BIN}" BINARY DEPENDS screen_fonts)
target_add_binary_data(${COMPONENT_LIB} "${FONT_MENU_BOLD_BIN}" BINARY DEPENDS screen_fonts)
