project(WiiDrv CXX)

set(WII_INI_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(WII_INI_DEFAULTS_CPP "${WII_INI_GENERATED_DIR}/WiiIniDefaults.cpp")
add_custom_command(
  OUTPUT "${WII_INI_DEFAULTS_CPP}"
  COMMAND "${CMAKE_COMMAND}"
    "-DUT_INI=${CMAKE_SOURCE_DIR}/../packaging/wii/System/UnrealTournament.ini"
    "-DUSER_INI=${CMAKE_SOURCE_DIR}/../packaging/wii/System/User.ini"
    "-DOUTPUT_CPP=${WII_INI_DEFAULTS_CPP}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedIni.cmake"
  DEPENDS
    "${CMAKE_SOURCE_DIR}/../packaging/wii/System/UnrealTournament.ini"
    "${CMAKE_SOURCE_DIR}/../packaging/wii/System/User.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedIni.cmake"
  VERBATIM
)

add_library(${PROJECT_NAME} ${LIB_TYPE} Src/WiiSystem.cpp Src/WiiIni.cpp ${WII_INI_DEFAULTS_CPP} Src/WiiNullDrivers.cpp Src/WiiVideo.cpp Src/WiiInput.cpp Src/WiiUSBInput.cpp Src/WiiAudio.cpp Src/WiiAudioMixer.cpp)

target_include_directories(${PROJECT_NAME}
  PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/Inc
  ${WII_INI_GENERATED_DIR}
)

target_link_libraries(${PROJECT_NAME} Engine Core xmplite wiidrc)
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
