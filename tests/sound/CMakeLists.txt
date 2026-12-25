if(BUILD_TESTING AND SCC1)
    add_executable(scc1_tests scc1_test.cpp ../../src/sound/snd_mpu401.c ../../src/sound/midi.c
        ../../src/sound/midi_lcd.c)
    target_include_directories(scc1_tests PRIVATE
        ${PROJECT_SOURCE_DIR}/src/include
        ${PROJECT_SOURCE_DIR}/src/cpu
        ${PROJECT_BINARY_DIR}/src/include)
    target_compile_definitions(scc1_tests PRIVATE USE_SCC1)
    target_compile_features(scc1_tests PRIVATE cxx_std_23)
    target_link_libraries(scc1_tests PRIVATE nuked_sc55 GTest::gtest_main)
    include(GoogleTest)
    gtest_discover_tests(scc1_tests)
endif()

if(BUILD_TESTING AND YAMAHA)
    add_subdirectory(yamaha)
endif()

if(BUILD_TESTING)
    include(../test_ipo.cmake)
    add_executable(io_conflict_tests io_conflict_test.c ../../src/io.c)
    add_executable(mpu401_config_tests ../config/mpu401_config_test.c ../../src/utils/ini.c)
    foreach(target io_conflict_tests mpu401_config_tests)
        target_include_directories(${target} PRIVATE
            ../../src/include ../../src/cpu ${PROJECT_BINARY_DIR}/src/include)
        target_compile_features(${target} PRIVATE c_std_11)
        enable_test_ipo(${target})
    endforeach()
    add_test(NAME io_conflict COMMAND io_conflict_tests)
    add_test(NAME mpu401_config COMMAND mpu401_config_tests mpu401-round-trip.cfg)
endif()

if(BUILD_TESTING AND MUNT AND NOT MUNT_EXTERNAL)
    add_executable(mt32_panel_tests mt32_panel_test.c ../../src/sound/midi_lcd.c)
    add_executable(mt32_controls_tests mt32_controls_test.c ../../src/sound/midi_lcd.c)
    foreach(target mt32_panel_tests mt32_controls_tests)
        target_include_directories(${target} PRIVATE
            ../../src/include ../../src/cpu ${PROJECT_BINARY_DIR}/src/include)
        enable_test_ipo(${target})
    endforeach()
    target_link_libraries(mt32_panel_tests PRIVATE mt32emu)
    add_test(NAME MT32.Controls COMMAND mt32_controls_tests)
    add_test(NAME MT32.RejectedROM COMMAND mt32_panel_tests "${CMAKE_CURRENT_SOURCE_DIR}/mt32_panel_test.c")
    add_test(NAME MT32.Panel COMMAND mt32_panel_tests)
    add_test(NAME MT32.SplitROM COMMAND mt32_panel_tests --split)
    set_tests_properties(MT32.Panel MT32.SplitROM PROPERTIES SKIP_RETURN_CODE 77)
endif()

if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(SOUNDCANVAS)
        add_executable(roland_plugin_tests roland_plugin_test.c)
        target_include_directories(roland_plugin_tests PRIVATE
            ../../src/include ../../src/cpu ${PROJECT_BINARY_DIR}/src/include)
        target_compile_options(roland_plugin_tests PRIVATE -ffunction-sections -fdata-sections)
        target_link_options(roland_plugin_tests PRIVATE -Wl,--gc-sections)
        add_test(NAME Roland.Plugins COMMAND roland_plugin_tests)
    endif()
    add_executable(mt32_88emu_tests mt32_88emu_test.c
        ../../src/sound/clap/clap_host.c ../../src/sound/clap/clap_event_list.c)
    target_include_directories(mt32_88emu_tests PRIVATE
        ../../src/sound/clap ../../src/include ${PROJECT_BINARY_DIR}/src/include)
    target_link_libraries(mt32_88emu_tests PRIVATE ${CMAKE_DL_LIBS})
    add_test(NAME MT32.Firmware COMMAND mt32_88emu_tests)
    set_tests_properties(MT32.Firmware PROPERTIES SKIP_RETURN_CODE 77)
    foreach(model sc155 sc155mkii nu10b sc8850)
        add_test(NAME Roland.Firmware.${model} COMMAND mt32_88emu_tests ${model})
        set_tests_properties(Roland.Firmware.${model} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()
endif()
