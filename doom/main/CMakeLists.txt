# Doom's firmware (ADR-004): the layer under PrBoom (its I_ functions), the console and the start. PrBoom's own data,
# prboom.wad, is built in; the IWAD is read from its partition
idf_component_register(
    SRCS doom_app.c doom_console.c doom_font.c doom_hud.c doom_menu.c doom_pad.c doom_port.c doom_save.c i_main.c i_network.c i_sound.c i_system.c i_video.c
    INCLUDE_DIRS .
    REQUIRES prboom board mini12864 esp_partition app_update esp_driver_uart esp_timer heap nvs_flash vfs bt esp_hid
    EMBED_FILES ../components/prboom/data/prboom.wad
    # Whole: the engine calls this layer (I_ functions) from its own library, which the linker reads after this one
    WHOLE_ARCHIVE)
# PrBoom's headers are 1999 C: their own true and false are keywords in C23 (ESP-IDF 6.1's default)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu17)

# The HUD's faces, made from the BDF files the mock-ups read, by the pager's scripts/bdf2font.py (ADR-004)
idf_build_get_property(python PYTHON)
set(FONT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../fonts")
set(FONT_TOOL "${CMAKE_CURRENT_LIST_DIR}/../../scripts/bdf2font.py")
set(FONT_DIGITS_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_hud_digits.bin")
set(FONT_TEXT_BIN "${CMAKE_CURRENT_BINARY_DIR}/font_hud_text.bin")
add_custom_command(OUTPUT "${FONT_DIGITS_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_DIR}/helvB08.bdf" "${FONT_DIGITS_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_DIR}/helvB08.bdf" VERBATIM)
add_custom_command(OUTPUT "${FONT_TEXT_BIN}"
    COMMAND "${python}" "${FONT_TOOL}" "${FONT_DIR}/helvR08.bdf" "${FONT_TEXT_BIN}"
    DEPENDS "${FONT_TOOL}" "${FONT_DIR}/helvR08.bdf" VERBATIM)
add_custom_target(hud_fonts DEPENDS "${FONT_DIGITS_BIN}" "${FONT_TEXT_BIN}")
target_add_binary_data(${COMPONENT_LIB} "${FONT_DIGITS_BIN}" BINARY DEPENDS hud_fonts)
target_add_binary_data(${COMPONENT_LIB} "${FONT_TEXT_BIN}" BINARY DEPENDS hud_fonts)
