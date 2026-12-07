add_executable(penombre_render render.cpp)
target_link_libraries(penombre_render PRIVATE penombre_core)

add_executable(penombre_test_sequencer ../tests/test_sequencer.cpp)
target_link_libraries(penombre_test_sequencer PRIVATE penombre_core)

add_executable(penombre_test_macros ../tests/test_macros.cpp)
target_link_libraries(penombre_test_macros PRIVATE penombre_core)
add_executable(penombre_test_tuning ../tests/test_tuning.cpp)
target_link_libraries(penombre_test_tuning PRIVATE penombre_core)
