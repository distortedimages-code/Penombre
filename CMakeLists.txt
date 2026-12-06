cmake_minimum_required(VERSION 3.22)
project(Penombre VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(PENOMBRE_BUILD_PLUGIN "Build the JUCE plugin (Standalone / VST3 / AU / LV2)" ON)
option(PENOMBRE_BUILD_TOOLS  "Build offline render tool and tests" ON)
set(PENOMBRE_JUCE_DIR "" CACHE PATH "Path to a local JUCE checkout (empty = download JUCE 9.0.6)")

add_subdirectory(core)

if(PENOMBRE_BUILD_PLUGIN AND NOT EMSCRIPTEN)
    if(PENOMBRE_JUCE_DIR AND EXISTS "${PENOMBRE_JUCE_DIR}/CMakeLists.txt")
        add_subdirectory("${PENOMBRE_JUCE_DIR}" JUCE)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 9.0.6
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()
    add_subdirectory(plugin)
endif()

if(PENOMBRE_BUILD_TOOLS AND NOT EMSCRIPTEN)
    add_subdirectory(tools)
endif()
