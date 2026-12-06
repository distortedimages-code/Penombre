file(GLOB_RECURSE PENOMBRE_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/clouds/*.cpp")

add_library(penombre_core STATIC ${PENOMBRE_CORE_SOURCES})
target_include_directories(penombre_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/.."
    "${CMAKE_CURRENT_SOURCE_DIR}/../third_party")
target_compile_features(penombre_core PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(penombre_core PRIVATE /O2 /W3)
else()
    target_compile_options(penombre_core PRIVATE -O3 -fno-math-errno -ffp-contract=fast -Wall -Wextra)
    if(EMSCRIPTEN)
        target_compile_options(penombre_core PRIVATE -msimd128)
    endif()
endif()
