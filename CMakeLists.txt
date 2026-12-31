# skate1 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(skate1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Default to the SDK submodule; pass -DREXSDK_DIR=... to use another checkout.
if(NOT REXSDK_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rexglue-sdk/CMakeLists.txt")
    set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rexglue-sdk" CACHE PATH "Path to rexglue-sdk source tree")
endif()

if(REXSDK_DIR AND EXISTS "${REXSDK_DIR}/include/rex/system/gpu_plugin.h")
    file(STRINGS "${REXSDK_DIR}/include/rex/system/gpu_plugin.h" SKATE1_CAPTURE_API
         REGEX "void SetCaptureResolveLength")
    if(NOT SKATE1_CAPTURE_API)
        message(FATAL_ERROR "The SDK needs the Skate 1 integration patch. Run python tools/apply_sdk.py from the project root before configuring.")
    endif()
endif()

if(APPLE)
    # The SDK's Vulkan staging helper resolves its ICD from the caller's
    # scope. The SDK subdirectory keeps its own REXGLUE_ROOT private.
    if(REXSDK_DIR)
        set(REXGLUE_ROOT "${REXSDK_DIR}")
    endif()
    function(skate1_macos_config target)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} "-DDEST=$<TARGET_FILE_DIR:${target}>/skate1.toml"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/macos_config.cmake"
            VERBATIM)
    endfunction()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    include(generated/rexglue.cmake)
else()
    # Fresh clone: codegen hasn't run yet. Configure only the SDK so the
    # `rexglue` tool can be built; reconfigure after `rexglue codegen`.
    if(NOT REXSDK_DIR)
        message(FATAL_ERROR "generated/rexglue.cmake is missing and REXSDK_DIR is not set. "
            "Initialize the SDK submodule (git submodule update --init --recursive) "
            "or pass -DREXSDK_DIR=<path to rexglue-sdk>.")
    endif()
    add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
    if(APPLE AND TARGET unit_tests)
        # Exercise the app-side staging rules on CI without any retail files.
        set_target_properties(rexglue PROPERTIES INSTALL_RPATH "@executable_path"
            BUILD_WITH_INSTALL_RPATH ON)
        add_executable(skate1_macos_smoke tools/macos_smoke.cpp)
        target_link_libraries(skate1_macos_smoke PRIVATE rex::runtime)
        rexglue_configure_target(skate1_macos_smoke GPU_PLUGINS xenos)
        skate1_macos_config(skate1_macos_smoke)
        add_executable(display_config_test tests/display_config_test.cpp)
        target_include_directories(display_config_test PRIVATE src "${REXSDK_DIR}/thirdparty/tomlplusplus/include")
        add_executable(photo_readback_test tests/photo_readback_test.cpp)
        target_sources(unit_tests PRIVATE tests/skate1_hooks_test.cpp
            src/skate1_intro_fx.cpp src/skate1_ultrawide.cpp)
        target_include_directories(unit_tests PRIVATE src)
    endif()
    message(STATUS "generated/rexglue.cmake not found: configured the SDK only. "
        "Build the rexglue target, run codegen, then reconfigure.")
    return()
endif()

# Sources
set(SKATE1_SOURCES
    src/main.cpp
    src/frame_cap.cpp
    src/scene_tiling.cpp
    src/skate1_camera.cpp
    src/skate1_display.cpp
    src/skate1_intro_fx.cpp
    src/skate1_name_entry.cpp
    src/skate1_photo_readback.cpp
    src/skate1_present_interval.cpp
    src/skate1_ultrawide.cpp
)

# Exe/window icon. The icon is the game's cover art, so it is not committed:
# drop your own src/skate1.ico in place to embed it.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/skate1.ico")
    enable_language(RC)
    list(APPEND SKATE1_SOURCES src/skate1.rc)
endif()

if(WIN32)
    add_executable(skate1 WIN32 ${SKATE1_SOURCES})
else()
    add_executable(skate1 ${SKATE1_SOURCES})
endif()

# Since SDK 0.10 the Xenos GPU emulation is a runtime-loaded plugin; this stages
# rexgpu-xenos next to the exe (the runtime config selects it via gpu_plugin).
rexglue_setup_target(skate1 GPU_PLUGINS xenos)
option(SKATE1_NATIVE_GPU "Build the experimental native Vulkan renderer" OFF)
if(SKATE1_NATIVE_GPU)
    include(src/native_gpu/renderer.cmake)
endif()
if(APPLE)
    skate1_macos_config(skate1)
endif()

option(SKATE1_PLAYTEST "Enable local portable test pad and guest frame capture" OFF)
if(SKATE1_PLAYTEST)
    target_sources(skate1 PRIVATE tests/playtest.cpp)
    target_compile_definitions(skate1 PRIVATE SKATE1_PLAYTEST)
endif()

if(TARGET unit_tests)
    enable_testing()
    add_executable(display_config_test tests/display_config_test.cpp)
    target_include_directories(display_config_test PRIVATE src "${REXSDK_DIR}/thirdparty/tomlplusplus/include")
    add_test(NAME skate1.display_config COMMAND display_config_test)
    add_executable(photo_readback_test tests/photo_readback_test.cpp)
    add_executable(photo_hooks_test tests/photo_hooks_test.cpp)
    add_dependencies(photo_hooks_test skate1_codegen)
    target_include_directories(photo_hooks_test PRIVATE . src generated/default)
    target_link_libraries(photo_hooks_test PRIVATE rex::runtime)
    rexglue_apply_target_settings(photo_hooks_test)
    set_target_properties(photo_hooks_test PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "$<TARGET_FILE_DIR:rexruntime>")
    add_test(NAME skate1.photo_hooks COMMAND photo_hooks_test)
    add_test(NAME skate1.photo_readback COMMAND photo_readback_test)
    target_sources(unit_tests PRIVATE
        tests/skate1_hooks_test.cpp
        src/skate1_intro_fx.cpp
        src/skate1_ultrawide.cpp
    )
    target_include_directories(unit_tests PRIVATE src)
endif()

# The SDK stages rexruntime for Windows and macOS. Linux also needs a copy
# beside the executable so $ORIGIN resolves it.
if(NOT WIN32 AND NOT APPLE AND TARGET rexruntime)
    if(TARGET rexgpu-xenos)
        # The portable copy of the plugin resolves the runtime beside it.
        set_target_properties(rexgpu-xenos PROPERTIES
            BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
    endif()
    add_custom_command(TARGET skate1 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:rexruntime> $<TARGET_FILE_DIR:skate1>
        VERBATIM
    )
endif()
