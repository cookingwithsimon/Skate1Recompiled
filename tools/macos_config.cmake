# Install defaults once. Preserve player changes on subsequent builds.
cmake_minimum_required(VERSION 3.25)
if(NOT DEST)
    message(FATAL_ERROR "Pass -DDEST=<path to skate1.toml>")
endif()
if(NOT EXISTS "${DEST}")
    file(READ "${CMAKE_CURRENT_LIST_DIR}/../config/skate1.runtime.toml" config)
    # The Mac runtime only registers the Vulkan backend.
    string(REGEX REPLACE "(^|\n)[ \t]*d3d12_[^\n]*" "" config "${config}")
    # Use single-pass scene rendering with lightweight edge smoothing on MoltenVK.
    string(REPLACE "scene_msaa_off = false" "scene_msaa_off = true\nvulkan_aa = 2" config "${config}")
    file(WRITE "${DEST}" "${config}")
endif()
