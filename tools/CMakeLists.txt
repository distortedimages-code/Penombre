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

add_executable(penombre_test_preview ../tests/test_preview.cpp)
target_link_libraries(penombre_test_preview PRIVATE penombre_core)
add_executable(penombre_test_macros ../tests/test_macros.cpp)
target_link_libraries(penombre_test_macros PRIVATE penombre_core)
add_executable(penombre_test_tuning ../tests/test_tuning.cpp)
target_link_libraries(penombre_test_tuning PRIVATE penombre_core)
add_executable(penombre_test_convolver ../tests/test_convolver.cpp)
target_link_libraries(penombre_test_convolver PRIVATE penombre_toolsupport)
if(NOT MSVC)
    target_compile_options(penombre_test_convolver PRIVATE -O2 -Wall -Wextra)
endif()

# Electric engine (tine piano, reed piano, tonewheel organ, Ondes): tests, measurements, renders (docs/electric/README.md)
add_executable(penombre_test_electric ../tests/engines/electric/test_electric.cpp)
target_link_libraries(penombre_test_electric PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_electric PRIVATE -O2 -Wall -Wextra)
endif()

# Voice effects, presets and the organic layer (docs/VOICE_FX.md)
add_executable(penombre_test_voicefx ../tests/test_voicefx.cpp)
target_link_libraries(penombre_test_voicefx PRIVATE penombre_core)
target_include_directories(penombre_test_voicefx PRIVATE "${CMAKE_SOURCE_DIR}/tests")
add_executable(penombre_test_presets ../tests/test_presets.cpp)
target_link_libraries(penombre_test_presets PRIVATE penombre_core)
add_executable(penombre_test_organic ../tests/test_organic.cpp)
target_link_libraries(penombre_test_organic PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_voicefx PRIVATE -O2 -Wall -Wextra)
endif()

# Preset audition: every factory preset of an engine through the full engine, on a short phrase
add_executable(penombre_audition audition.cpp)
target_link_libraries(penombre_audition PRIVATE penombre_toolsupport)
if(NOT MSVC)
    target_compile_options(penombre_audition PRIVATE -O2 -Wall -Wextra)
endif()

# Voices engine (physical singing voice and choir): tests, measurements, renders (tests/engines/voices/,
# docs/voices/). Run from the repository root: build/tools/penombre_test_voices [quick | only <test>...]
add_executable(penombre_test_voices ../tests/engines/voices/test_voices.cpp)
target_link_libraries(penombre_test_voices PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_voices PRIVATE -O2 -Wall -Wextra)
endif()

# "Strings" engine (docs/strings/README.md): tests, measurements and renders (run from the repository root).
add_executable(penombre_test_strings ../tests/engines/strings/test_strings.cpp)
target_link_libraries(penombre_test_strings PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_strings PRIVATE -O2 -Wall -Wextra)
endif()

# ---- Piano engine (core/src/engines/piano): measurements, tests, renders (tests/engines/piano)
add_executable(penombre_test_piano ../tests/engines/piano/test_piano.cpp)
target_link_libraries(penombre_test_piano PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_piano PRIVATE -O2 -Wall -Wextra)
endif()

# "Analog" engine (poly voice cards, mono ladder synth, string machine): tests, measurements, renders
# (tests/engines/analog/, docs/analog/README.md). Run from the repository root: build/tools/penombre_test_analog
add_executable(penombre_test_analog ../tests/engines/analog/test_analog.cpp)
target_link_libraries(penombre_test_analog PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_analog PRIVATE -O2 -Wall -Wextra)
endif()

# ---- Resonators engine (bells, bowls, gongs, plates, membranes, wood, stone, glass): tests, measurements, renders
# (tests/engines/resonators, docs/resonators). Run from the repository root: build/tools/penombre_test_resonators [quick | only <test>...]
add_executable(penombre_test_resonators ../tests/engines/resonators/test_resonators.cpp)
target_link_libraries(penombre_test_resonators PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_resonators PRIVATE -O2 -Wall -Wextra)
endif()

# "Lames" engine (UI: Mallets; marimba, vibraphone, glockenspiel ... docs/lames/README.md): tests, measurements and
# renders (run from the repository root): build/tools/penombre_test_lames [quick | mp3 | only <test>...]
add_executable(penombre_test_lames ../tests/engines/lames/test_lames.cpp)
target_link_libraries(penombre_test_lames PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_lames PRIVATE -O2 -Wall -Wextra)
endif()

# "Winds" engine (docs/winds/README.md): tests, measurements and renders. Run from the repository root:
#   build/tools/penombre_test_winds [quick] [only <test> ...]
add_executable(penombre_test_winds ../tests/engines/winds/test_winds.cpp)
target_link_libraries(penombre_test_winds PRIVATE penombre_core)
if(NOT MSVC)
    target_compile_options(penombre_test_winds PRIVATE -O2 -Wall -Wextra)
endif()
