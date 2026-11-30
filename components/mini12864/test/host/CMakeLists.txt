# The driver's core built on the PC, with the emulated panel's port: it needs nothing but C (ADR-003). The options
# are the component's: -DMINI12864_GREY=OFF and the like build the opt-outs.
cmake_minimum_required(VERSION 3.16)
project(mini12864_host_test C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_subdirectory(../.. mini12864)
add_executable(test test_main.c port_host.c)
target_link_libraries(test PRIVATE mini12864)
if (MSVC)
    target_compile_options(mini12864 PRIVATE /W4 /WX /wd4100)
    target_compile_options(test PRIVATE /W4 /wd4100)
else()
    target_compile_options(mini12864 PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)
endif()
