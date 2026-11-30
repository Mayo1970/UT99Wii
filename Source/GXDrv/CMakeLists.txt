project(GXDrv CXX)

add_library(${PROJECT_NAME} ${LIB_TYPE} Src/GXDrv.cpp Src/GXDraw.cpp Src/GXTextureCache.cpp Src/GXTextureConvert.cpp)

target_include_directories(${PROJECT_NAME}
  PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/Inc
)

target_link_libraries(${PROJECT_NAME} WiiDrv Engine Core)
target_compile_definitions(${PROJECT_NAME} PRIVATE GXDRV_EXPORTS UPACKAGE_NAME=${PROJECT_NAME})
