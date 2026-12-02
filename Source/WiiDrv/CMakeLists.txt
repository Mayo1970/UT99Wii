project(WiiDrv CXX)

add_library(${PROJECT_NAME} ${LIB_TYPE} Src/WiiSystem.cpp Src/WiiNullDrivers.cpp Src/WiiVideo.cpp Src/WiiInput.cpp Src/WiiUSBInput.cpp Src/WiiAudio.cpp Src/WiiAudioMixer.cpp)

target_include_directories(${PROJECT_NAME}
  PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/Inc
)

target_link_libraries(${PROJECT_NAME} Engine Core xmplite)
target_compile_definitions(${PROJECT_NAME} PRIVATE WIIDRV_EXPORTS UPACKAGE_NAME=${PROJECT_NAME})

if(UT99WII_DRV_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_DRV_TEST)
endif()

if(UT99WII_INPUT_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_INPUT_TEST)
endif()

if(UT99WII_NET_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_NET_TEST)
endif()

if(UT99WII_AUDIO_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_AUDIO_TEST)
endif()
