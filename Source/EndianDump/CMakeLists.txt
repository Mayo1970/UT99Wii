project(EndianDump CXX)

add_executable(${PROJECT_NAME} Src/EndianDump.cpp)

target_compile_definitions(${PROJECT_NAME} PRIVATE UNREAL_EXPORTS UPACKAGE_NAME=${PROJECT_NAME})

target_link_libraries(${PROJECT_NAME} PRIVATE
  -Wl,--whole-archive Core Engine Render IpDrv Fire -Wl,--no-whole-archive
  ${SDL2_LIBRARY} dl pthread m
)
