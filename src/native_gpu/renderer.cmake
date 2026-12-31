# Kurtisone/Skate1Native v0.3.6. Keep the renderer and locally compiled
# title shaders outside this tree. No download or cache required by default.
if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The native renderer currently needs Windows or Linux.")
endif()
set(SKATE1_NATIVE_SOURCE "" CACHE PATH "Skate1Native v0.3.6 checkout")
set(SKATE1_SHADER_CACHE "${SKATE1_NATIVE_SOURCE}/out/native/shader_cache.cpp"
    CACHE FILEPATH "Local XenosRecomp cache generated from your game")
set(native_dir "${SKATE1_NATIVE_SOURCE}/src/native_gpu")
if(NOT EXISTS "${native_dir}/native_gpu.cpp" OR NOT EXISTS "${SKATE1_SHADER_CACHE}")
    message(FATAL_ERROR "Set SKATE1_NATIVE_SOURCE and generate SKATE1_SHADER_CACHE with tools/d3d/build_shader_cache.sh in that checkout.")
endif()
add_subdirectory("${SKATE1_NATIVE_SOURCE}/third_party/plume" plume EXCLUDE_FROM_ALL)
find_package(Git REQUIRED)
set(platform_dir "${CMAKE_CURRENT_BINARY_DIR}/native_platform")
set(patches upload.patch output.patch scale.patch)
configure_file("${CMAKE_CURRENT_LIST_DIR}/pack.h" "${platform_dir}/pack.h" COPYONLY)
set(sources renderer.cpp frame_capture.cpp live_renderer.cpp)
if(WIN32)
    list(APPEND patches windows.patch)
    target_compile_definitions(skate1 PRIVATE NOMINMAX
        "SKATE1_GPU_MODULE=L\"$<TARGET_FILE_NAME:rexgpu-xenos>\"")
else()
    target_link_libraries(skate1 PRIVATE X11 ${CMAKE_DL_LIBS})
endif()
# Apply compatibility fixes in a build-local copy. Never edit the source checkout.
foreach(file IN LISTS sources)
    configure_file("${native_dir}/${file}" "${platform_dir}/${file}" @ONLY NEWLINE_STYLE UNIX)
endforeach()
foreach(file IN LISTS patches)
    configure_file("${CMAKE_CURRENT_LIST_DIR}/${file}" "${platform_dir}/${file}" @ONLY NEWLINE_STYLE UNIX)
endforeach()
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_CURRENT_BINARY_DIR}"
    "${GIT_EXECUTABLE}" -c core.autocrlf=false apply -p2 ${patches}
    WORKING_DIRECTORY "${platform_dir}" COMMAND_ERROR_IS_FATAL ANY)
target_sources(skate1 PRIVATE
    "${SKATE1_NATIVE_SOURCE}/third_party/smol-v/smolv.cpp"
    "${native_dir}/native_gpu.cpp" "${platform_dir}/frame_capture.cpp"
    "${platform_dir}/live_renderer.cpp" "${platform_dir}/renderer.cpp"
    "${native_dir}/shader_registry.cpp" "${SKATE1_SHADER_CACHE}")
target_compile_definitions(skate1 PRIVATE SKATE1_NATIVE_GPU=1)
target_include_directories(skate1 PRIVATE "${native_dir}" "${REXSDK_DIR}/thirdparty/xxHash"
    "${SKATE1_NATIVE_SOURCE}/third_party/plume" "${SKATE1_NATIVE_SOURCE}/third_party/smol-v")
target_link_libraries(skate1 PRIVATE plume)
target_sources(rexgpu-xenos PRIVATE "${CMAKE_CURRENT_LIST_DIR}/presenter.cpp")
set(command_processor "${REXSDK_DIR}/src/graphics/command_processor.cpp")
file(STRINGS "${command_processor}" gamma_hook REGEX "PublishNativeGamma")
file(STRINGS "${REXSDK_DIR}/include/rex/graphics/native_guest_renderer.h" size_hook
    REGEX "SetNativeGuestOutputSize")
if(NOT gamma_hook OR NOT size_hook)
    message(FATAL_ERROR "Native display changes require the SDK update. Run python tools/apply_sdk.py.")
endif()
set_property(SOURCE "${command_processor}" TARGET_DIRECTORY rexgpu-xenos APPEND
    PROPERTY COMPILE_DEFINITIONS SKATE1_NATIVE_GAMMA=1)
