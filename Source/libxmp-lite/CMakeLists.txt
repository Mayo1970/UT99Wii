project(xmplite C)

file(GLOB LIBXMP_SOURCES CONFIGURE_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/loaders/*.c"
)

add_library(xmplite STATIC ${LIBXMP_SOURCES})
set_target_properties(xmplite PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(xmplite PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_include_directories(xmplite PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_definitions(xmplite PRIVATE LIBXMP_CORE_PLAYER LIBXMP_STATIC)
target_compile_options(xmplite PRIVATE -O2 -include "${CMAKE_CURRENT_SOURCE_DIR}/WiiXmpAlloc.h")
