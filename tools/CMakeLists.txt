# Offline tools and tests. IrFiles.cpp reads assets/ir/*.flac with dr_flac (public domain / MIT-0).
add_library(penombre_toolsupport STATIC IrFiles.cpp)
target_link_libraries(penombre_toolsupport PUBLIC penombre_core)
target_include_directories(penombre_toolsupport PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(penombre_toolsupport PRIVATE PENOMBRE_IR_DIR="${CMAKE_SOURCE_DIR}/assets/ir")
if(NOT MSVC)
    target_compile_options(penombre_toolsupport PRIVATE -O2 -Wall -Wextra)
endif()

add_executable(penombre_render render.cpp)
target_link_libraries(penombre_render PRIVATE penombre_toolsupport)

add_executable(penombre_test_sequencer ../tests/test_sequencer.cpp)
target_link_libraries(penombre_test_sequencer PRIVATE penombre_core)

add_executable(penombre_test_macros ../tests/test_macros.cpp)
target_link_libraries(penombre_test_macros PRIVATE penombre_core)
add_executable(penombre_test_tuning ../tests/test_tuning.cpp)
target_link_libraries(penombre_test_tuning PRIVATE penombre_core)
add_executable(penombre_test_convolver ../tests/test_convolver.cpp)
target_link_libraries(penombre_test_convolver PRIVATE penombre_toolsupport)
if(NOT MSVC)
    target_compile_options(penombre_test_convolver PRIVATE -O2 -Wall -Wextra)
endif()

# Voices engine (physical singing voice and choir): tests, measurements, renders (tests/engines/voices/,
# docs/voices/). Run from the repository root: build/tools/penombre_test_voices [quick | only <test>...]
add_executable(penombre_test_voices ../tests/engines/voices/test_voices.cpp)
target_link_libraries(penombre_test_voices PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_voices PRIVATE -O2 -Wall -Wextra)
endif()
