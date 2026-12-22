if(BUILD_TESTING AND SCC1)
    add_executable(scc1_tests scc1_test.cpp ../../src/sound/snd_mpu401.c ../../src/sound/midi.c)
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
