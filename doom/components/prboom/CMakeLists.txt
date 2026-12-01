# PrBoom 2.5.0 as esp32-doom carries it (ADR-004): the engine, built as taken. Its own compiler warnings are turned
# off here only: it is an engine we do not own (ADR-004 states the exception to AGENTS.md's rule). The layer under it,
# the I_ functions, is Doom's firmware's main component
file(GLOB PRBOOM_SRCS "${CMAKE_CURRENT_LIST_DIR}/*.c")
idf_component_register(SRCS ${PRBOOM_SRCS}
                       INCLUDE_DIRS include
                       REQUIRES prboom-wad-tables)
target_compile_definitions(${COMPONENT_LIB} PUBLIC HAVE_CONFIG_H)
# PrBoom is 1999 C: it defines its own true and false, keywords in C23 (ESP-IDF 6.1's default)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu17 -w -fno-strict-aliasing)
# The engine calls the layer under it (I_*, in main) and main calls the engine: one group for the linker
set_property(TARGET ${COMPONENT_LIB} APPEND PROPERTY LINK_INTERFACE_MULTIPLICITY 3)
