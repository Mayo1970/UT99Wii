project(wiidrc C)

add_library(wiidrc STATIC src/wiidrc.c)
set_target_properties(wiidrc PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(wiidrc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_options(wiidrc PRIVATE -O2)
