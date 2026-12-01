# Doom's trigonometric and gamma tables, as C arrays (esp32-doom), instead of lumps of prboom.wad
idf_component_register(SRCS GAMMATBL.c SINETABL.c TANGTABL.c TANTOANG.c INCLUDE_DIRS include)
