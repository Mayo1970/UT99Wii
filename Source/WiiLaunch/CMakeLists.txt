project(UT99Wii CXX)

set(CMAKE_EXECUTABLE_SUFFIX ".elf")

add_executable(${PROJECT_NAME} Src/WiiLaunch.cpp)

target_compile_definitions(${PROJECT_NAME} PRIVATE UNREAL_EXPORTS UPACKAGE_NAME=${PROJECT_NAME})

if(UT99WII_ENDIAN_DUMP)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_ENDIAN_DUMP)
endif()

if(UT99WII_MEM_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_MEM_TEST)
endif()

if(UT99WII_DRV_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_DRV_TEST)
endif()

if(UT99WII_SMOKE_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_SMOKE_TEST)
endif()

if(UT99WII_RENDER_SMOKE)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiRenderSmoke.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_RENDER_SMOKE)
endif()

if(UT99WII_FULL_SMOKE)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiFullSmoke.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_FULL_SMOKE)
endif()

if(UT99WII_INPUT_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiInputTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_INPUT_TEST)
endif()

if(UT99WII_AUDIO_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiAudioTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_AUDIO_TEST)
endif()

if(UT99WII_VIDEO_TEST)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_VIDEO_TEST)
endif()

if(UT99WII_TEX_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiTexTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_TEX_TEST)
endif()

if(UT99WII_DRAW_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiDrawTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_DRAW_TEST)
endif()

if(UT99WII_NET_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiNetTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_NET_TEST)
endif()

if(UT99WII_SETTINGS_TEST)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiSettingsTest.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_SETTINGS_TEST)
endif()

if(UT99WII_LOG_FILE)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_LOG_FILE)
endif()

if(UT99WII_PROFILE)
  target_sources(${PROJECT_NAME} PRIVATE Src/WiiProfileRun.cpp)
  target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_PROFILE_WINDOW=${UT99WII_PROFILE_WINDOW})
endif()

if(UT99WII_PROFILE_RUN)
  target_compile_definitions(${PROJECT_NAME} PRIVATE
    UT99WII_PROFILE_RUN
    UT99WII_PROFILE_SECONDS=${UT99WII_PROFILE_SECONDS}
    "UT99WII_PROFILE_MAP=\"${UT99WII_PROFILE_MAP}\"")
  if(UT99WII_PROFILE_NOSAMPLE)
    target_compile_definitions(${PROJECT_NAME} PRIVATE UT99WII_PROFILE_NOSAMPLE)
  endif()
  if(NOT UT99WII_PROFILE_CYCLE STREQUAL "")
    string(REPLACE ";" "," UT99WII_PROFILE_CYCLE_LIST "${UT99WII_PROFILE_CYCLE}")
    target_compile_definitions(${PROJECT_NAME} PRIVATE "UT99WII_PROFILE_CYCLE=\"${UT99WII_PROFILE_CYCLE_LIST}\"")
  endif()
endif()

set(LINK_PACKAGES ${INSTALL_TARGETS})
target_link_libraries(${PROJECT_NAME} PRIVATE
  -Wl,--whole-archive ${LINK_PACKAGES} -Wl,--no-whole-archive
  xmplite fat wiiuse bte wiikeyboard asnd ogc m pthread
)

find_program(WII_ELF2DOL elf2dol HINTS "${DEVKITPRO}/tools/bin")
if(NOT WII_ELF2DOL)
  message(FATAL_ERROR "elf2dol not found in PATH or ${DEVKITPRO}/tools/bin")
endif()

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
  COMMAND "${WII_ELF2DOL}" "$<TARGET_FILE:${PROJECT_NAME}>" "${CMAKE_BINARY_DIR}/boot.dol"
  COMMENT "Converting UT99Wii ELF to boot.dol"
  VERBATIM
)
