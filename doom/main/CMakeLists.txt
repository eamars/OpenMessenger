# Doom's firmware (ADR-004): the layer under PrBoom (its I_ functions), the console and the start. PrBoom's own data,
# prboom.wad, is built in; the IWAD is read from its partition
idf_component_register(
    SRCS doom_app.c doom_console.c doom_port.c i_main.c i_network.c i_sound.c i_system.c i_video.c
    INCLUDE_DIRS .
    REQUIRES prboom board mini12864 esp_partition app_update esp_driver_uart esp_timer heap nvs_flash vfs
    EMBED_FILES ../components/prboom/data/prboom.wad)
# PrBoom's headers are 1999 C: their own true and false are keywords in C23 (ESP-IDF 6.1's default)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu17)
