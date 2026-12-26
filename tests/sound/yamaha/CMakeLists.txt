# Tests of the Yamaha DB50XG/DB60XG core (src/sound/yamaha) and of the 86Box
# device around it. Those that need the boards' ROMs are skipped unless
# YAMAHA_ROM_DIR names the folder that holds db50xg/ and db60xg/.
set(core ${PROJECT_SOURCE_DIR}/src/sound/yamaha)
include(GoogleTest)

# The core by itself: its stand-in for MAME, the two SWP00 fixes and, with ROMs,
# its output against MAME's. midi_player and session play a MIDI file into a
# board with MAME's timing. They are test tools and not part of 86Box.
# The VL1 scanner test runs the v2 interrupt handler on the bundled 68000.
set(musashi ${PROJECT_SOURCE_DIR}/src/sound/musashi)
set(musashi_sources ${musashi}/m68kcpu.c ${musashi}/m68kops.c ${musashi}/softfloat/softfloat.c)
set_source_files_properties(${musashi_sources}
    PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
find_package(ZLIB REQUIRED)
add_executable(yamaha_core_tests chip_test.cpp board_test.cpp midi_player.cpp session.cpp
    xm234a00_test.cpp vl1_test.cpp ${musashi_sources})
target_include_directories(yamaha_core_tests PRIVATE
    ${musashi} ${core} ${core}/compat ${core}/mame ${core}/mame/emu ${core}/generated)
target_compile_definitions(yamaha_core_tests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
target_link_libraries(yamaha_core_tests PRIVATE yamaha_xg ZLIB::ZLIB GTest::gtest_main)

# The device, built twice: on a stand-in for the core that records what it is
# sent (no ROMs needed), and on the real core.
find_package(Threads REQUIRED)
foreach(target yamaha_device_tests yamaha_device_rom_tests)
    add_executable(${target} device_test.cpp ../../../src/sound/midi.c ../../../src/sound/midi_lcd.c)
    target_include_directories(${target} PRIVATE
        ${PROJECT_SOURCE_DIR}/src/include ${PROJECT_SOURCE_DIR}/src/cpu ${PROJECT_BINARY_DIR}/src/include)
    target_compile_definitions(${target} PRIVATE USE_YAMAHA)
    target_link_libraries(${target} PRIVATE GTest::gtest_main Threads::Threads) # the MU90's render thread
endforeach()
target_compile_definitions(yamaha_device_rom_tests PRIVATE REAL_CORE)
target_link_libraries(yamaha_device_rom_tests PRIVATE yamaha_xg)

foreach(target yamaha_core_tests yamaha_device_tests yamaha_device_rom_tests)
    target_compile_features(${target} PRIVATE cxx_std_20)
    gtest_discover_tests(${target} TEST_PREFIX Yamaha.)
endforeach()

# The opcode tables in src/sound/yamaha/generated against their generator.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME Yamaha.H8TablesMatchTheirGenerator
        COMMAND ${CMAKE_COMMAND} -D PYTHON=${Python3_EXECUTABLE} -D CORE=${core}
                -D OUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/h8-generated
                -P ${CMAKE_CURRENT_SOURCE_DIR}/check_h8_tables.cmake)
endif()
