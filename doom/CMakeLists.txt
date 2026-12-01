# Doom's firmware (ADR-004): its own ESP-IDF project, flashed into the unit's second app slot beside the pager by
# scripts/flash_doom.ps1. It shares the repository's board and grey driver, and the pager's partition table
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../components/board" "${CMAKE_CURRENT_LIST_DIR}/../components/mini12864")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
# The pager tells this slot apart by this name (main/services/doom_slot.h)
project(OpenMessengerDoom)
