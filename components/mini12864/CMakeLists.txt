# The mini 12864's grey driver. One list of files and requirements, registered by whoever imports it:
#   - ot_module(), where the importer has it (OpenTrickler, on every chip; its ADR-006),
#   - idf_component_register() under ESP-IDF (this repository),
#   - a plain static library otherwise (a build on the PC: the core needs nothing but C).
# The options are the same everywhere (include/mini12864_config.h): CONFIG_MINI12864_* from Kconfig under ESP-IDF,
# MINI12864_* as CMake options elsewhere.

if (DEFINED ESP_PLATFORM OR COMMAND idf_component_register)
    set(mini12864_calibrate ${CONFIG_MINI12864_CALIBRATE})
    set(mini12864_lvgl ${CONFIG_MINI12864_LVGL})
    set(mini12864_port_esp_idf ${CONFIG_MINI12864_PORT_ESP_IDF})
else()
    option(MINI12864_GREY "Grey by frame-rate control" ON)
    option(MINI12864_DOUBLE_BUFFER "A copy of the picture as presented" ON)
    option(MINI12864_CALIBRATE "The calibration page" ON)
    option(MINI12864_LVGL "LVGL's display on the driver" OFF)
    set(mini12864_calibrate ${MINI12864_CALIBRATE})
    set(mini12864_lvgl ${MINI12864_LVGL})
    set(mini12864_port_esp_idf OFF)
endif()

set(mini12864_srcs src/mini12864.c src/tone.c src/planes.c src/uc1701.c src/draw.c)
set(mini12864_include include)
set(mini12864_requires "")
set(mini12864_priv_requires "")
if (mini12864_calibrate)
    list(APPEND mini12864_srcs src/calibrate.c)
endif()
if (mini12864_lvgl)
    list(APPEND mini12864_srcs src/lvgl_display.c)
    if (COMMAND ot_module OR NOT DEFINED ESP_PLATFORM)
        # Under ESP-IDF's own build the component manager adds LVGL from idf_component.yml, by the same option
        list(APPEND mini12864_requires lvgl)
    endif()
endif()
if (mini12864_port_esp_idf)
    list(APPEND mini12864_srcs port/esp_idf/mini12864_esp_idf.c)
    list(APPEND mini12864_include port/esp_idf/include)
endif()
if (DEFINED ESP_PLATFORM AND NOT COMMAND ot_module)
    # Named whatever Kconfig says: ESP-IDF reads a component's requirements before the configuration is known. Public:
    # the port's header names the SPI host and GPIO types
    list(APPEND mini12864_requires esp_driver_spi esp_driver_gpio)
    list(APPEND mini12864_priv_requires esp_timer freertos heap hal soc)
endif()

if (COMMAND ot_module)
    ot_module(SRCS ${mini12864_srcs}
              INCLUDE_DIRS ${mini12864_include}
              PRIV_INCLUDE_DIRS src
              REQUIRES ${mini12864_requires}
              PRIV_REQUIRES ${mini12864_priv_requires})
elseif (DEFINED ESP_PLATFORM OR COMMAND idf_component_register)
    idf_component_register(SRCS ${mini12864_srcs}
                           INCLUDE_DIRS ${mini12864_include}
                           PRIV_INCLUDE_DIRS src
                           REQUIRES ${mini12864_requires}
                           PRIV_REQUIRES ${mini12864_priv_requires})
else()
    add_library(mini12864 STATIC ${mini12864_srcs})
    target_include_directories(mini12864 PUBLIC ${mini12864_include} PRIVATE src)
    foreach(option GREY DOUBLE_BUFFER CALIBRATE LVGL)
        if (MINI12864_${option})
            target_compile_definitions(mini12864 PUBLIC MINI12864_${option}=1)
        else()
            target_compile_definitions(mini12864 PUBLIC MINI12864_${option}=0)
        endif()
    endforeach()
    target_link_libraries(mini12864 PUBLIC ${mini12864_requires})
    if (NOT MSVC)
        target_link_libraries(mini12864 PUBLIC m)
    endif()
endif()
