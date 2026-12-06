cmake_minimum_required(VERSION 3.22)
project(StuntCarVR LANGUAGES C CXX)

# Builds the Meta Quest VR version of Stunt Car Remake.
#  * Android (from android/app/build.gradle): libstuntcarvr.so for a NativeActivity
#  * Desktop Linux: vr_test, a headless test harness (EGL + GLES3) that renders
#    eye images to PNG files

set(GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")

set(GAME_SOURCES
    ${GAME_DIR}/3D_Engine.cpp
    ${GAME_DIR}/Atlas.cpp
    ${GAME_DIR}/Backdrop.cpp
    ${GAME_DIR}/Car.cpp
    ${GAME_DIR}/Car_Behaviour.cpp
    ${GAME_DIR}/Opponent_Behaviour.cpp
    ${GAME_DIR}/StuntCarRacer.cpp
    ${GAME_DIR}/Track.cpp
    ${GAME_DIR}/wavefunctions.cpp
    ${GAME_DIR}/XBOXController.cpp
    ${GAME_DIR}/sound_openal.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/dx_vr.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/vr_font.cpp
)

set(GAME_DEFINES linux=1 VR_QUEST=1 SOUND_OPENAL=1)
set(GAME_INCLUDES
    ${GAME_DIR}
    ${GAME_DIR}/Common
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/glm
)

if(ANDROID)
    # ---- OpenAL Soft (built from source)
    include(FetchContent)
    set(ALSOFT_UTILS OFF CACHE BOOL "" FORCE)
    set(ALSOFT_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(ALSOFT_TESTS OFF CACHE BOOL "" FORCE)
    set(ALSOFT_INSTALL OFF CACHE BOOL "" FORCE)
    set(ALSOFT_INSTALL_CONFIG OFF CACHE BOOL "" FORCE)
    set(ALSOFT_INSTALL_HRTF_DATA OFF CACHE BOOL "" FORCE)
    set(ALSOFT_INSTALL_AMBDEC_PRESETS OFF CACHE BOOL "" FORCE)
    set(ALSOFT_EMBED_HRTF_DATA OFF CACHE BOOL "" FORCE)
    set(LIBTYPE SHARED CACHE STRING "" FORCE)
    FetchContent_Declare(openal
        GIT_REPOSITORY https://github.com/kcat/openal-soft.git
        GIT_TAG 1.24.3
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(openal)

    # ---- OpenXR loader (prefab package from Maven, see build.gradle)
    find_package(OpenXR REQUIRED CONFIG)

    add_library(native_app_glue STATIC
        ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
    target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)

    add_library(stuntcarvr SHARED ${GAME_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/android/main.cpp)
    target_compile_definitions(stuntcarvr PRIVATE ${GAME_DEFINES} XR_USE_PLATFORM_ANDROID XR_USE_GRAPHICS_API_OPENGL_ES)
    target_include_directories(stuntcarvr PRIVATE ${GAME_INCLUDES})
    target_link_libraries(stuntcarvr PRIVATE
        native_app_glue OpenXR::openxr_loader OpenAL::OpenAL
        android log EGL GLESv3)
    # make sure ANativeActivity_onCreate is exported
    target_link_options(stuntcarvr PRIVATE "-u" "ANativeActivity_onCreate")
else()
    find_library(EGL_LIB EGL REQUIRED)
    find_library(GLES_LIB GLESv2 REQUIRED)
    find_library(OPENAL_LIB openal)
    if(NOT OPENAL_LIB)
        find_library(OPENAL_LIB NAMES libopenal.so.1 REQUIRED)
    endif()
    add_executable(vr_test ${GAME_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/desktop/test_main.cpp)
    target_compile_definitions(vr_test PRIVATE ${GAME_DEFINES})
    target_include_directories(vr_test PRIVATE ${GAME_INCLUDES})
    target_link_libraries(vr_test PRIVATE ${EGL_LIB} ${GLES_LIB} ${OPENAL_LIB} m)
endif()

foreach(t stuntcarvr vr_test)
    if(TARGET ${t})
        set_target_properties(${t} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS YES)
        target_compile_options(${t} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wno-write-strings -Wno-narrowing -Wno-c++11-narrowing -Wno-unused-value>
            -fsigned-char -Wno-format -Wno-deprecated-declarations "-Wno-#warnings")
    endif()
endforeach()

if(NOT ANDROID)
    add_executable(vr_play ${GAME_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/desktop/play_main.cpp)
    target_compile_definitions(vr_play PRIVATE ${GAME_DEFINES})
    target_include_directories(vr_play PRIVATE ${GAME_INCLUDES})
    target_link_libraries(vr_play PRIVATE ${EGL_LIB} ${GLES_LIB} ${OPENAL_LIB} m)
    set_target_properties(vr_play PROPERTIES CXX_STANDARD 17 CXX_EXTENSIONS YES)
    target_compile_options(vr_play PRIVATE -fsigned-char -Wno-format -Wno-write-strings -Wno-c++11-narrowing "-Wno-#warnings")
endif()
