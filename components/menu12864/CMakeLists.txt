# OpenTrickler's menu system for the mini 12864: a navigator (no pixels) and its LVGL view. One list of files and
# requirements, registered as components/mini12864's is: by ot_module() where the importer has it (OpenTrickler), by
# idf_component_register() under ESP-IDF, as a plain static library otherwise.
set(menu12864_srcs src/menu_nav.c src/menu_view.c)

if (COMMAND ot_module)
    ot_module(SRCS ${menu12864_srcs}
              INCLUDE_DIRS include
              REQUIRES lvgl)
elseif (DEFINED ESP_PLATFORM OR COMMAND idf_component_register)
    # LVGL comes from idf_component.yml
    idf_component_register(SRCS ${menu12864_srcs}
                           INCLUDE_DIRS include)
else()
    add_library(menu12864 STATIC ${menu12864_srcs})
    target_include_directories(menu12864 PUBLIC include)
    target_link_libraries(menu12864 PUBLIC lvgl)
endif()
