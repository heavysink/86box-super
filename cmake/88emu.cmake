include(GNUInstallDirs)
find_package(Git REQUIRED)

set(gear "${CMAKE_SOURCE_DIR}/gearmulator")
if(EXISTS "${CMAKE_SOURCE_DIR}/.git")
    execute_process(COMMAND "${GIT_EXECUTABLE}" submodule update --init --depth 1 -- gearmulator
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" RESULT_VARIABLE result)
    if(result EQUAL 0)
        execute_process(COMMAND "${GIT_EXECUTABLE}" submodule update --init --recursive --depth 1 --
            source/cpu/dsp56300 source/cpu/mc68k source/3rdparty/cpp-terminal
            source/3rdparty/lunasvg source/3rdparty/freetype source/3rdparty/RmlUi
            source/3rdparty/clap-juce-extensions
            WORKING_DIRECTORY "${gear}" RESULT_VARIABLE result)
    endif()
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot initialize Gearmulator. Populate the submodules or use -DBUNDLE_88EMU=OFF.")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --absolute-git-dir
        WORKING_DIRECTORY "${gear}" OUTPUT_VARIABLE gear_git OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(gear_head "${gear_git}/HEAD")
elseif(NOT EXISTS "${gear}/CMakeLists.txt")
    message(FATAL_ERROR "BUNDLE_88EMU requires a populated gearmulator submodule.")
endif()

# Gearmulator expects to be a top-level project. Patch only a private build copy.
set(stage "${CMAKE_BINARY_DIR}/88emu/src")
set(plugin_dir "${CMAKE_BINARY_DIR}/src/roms/plugins")
set(plugin "${plugin_dir}/88emuClapHeadless.clap")
set(patches tools/88emu-sc55mkii.diff tools/88emu-mt32.diff tools/88emu-sc88.diff tools/88emu-modules.diff)
list(TRANSFORM patches PREPEND "${CMAKE_SOURCE_DIR}/")
set(headers "${CMAKE_SOURCE_DIR}/src/sound/clap")
set(emu "${stage}/source/ronaldo/88emu")
add_custom_command(OUTPUT "${plugin}"
    COMMAND "${CMAKE_COMMAND}" -Dgear=${gear} -Dstage=${stage} -P "${CMAKE_CURRENT_LIST_DIR}/stage-88emu.cmake"
    COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_BINARY_DIR}/88emu"
            "${GIT_EXECUTABLE}" -C "${stage}" apply --no-index ${patches}
    COMMAND "${CMAKE_COMMAND}" -E copy "${headers}/emu88_module.h" "${emu}/88lib/"
    COMMAND "${CMAKE_COMMAND}" -E copy "${headers}/emu88_sc55.h" "${headers}/emu88_mt32.h" "${emu}/88emuClapHeadless/"
    COMMAND "${CMAKE_COMMAND}" -S "${stage}" -B 88emu/build -G "${CMAKE_GENERATOR}"
            -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
            "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}" "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DCMAKE_LIBRARY_OUTPUT_DIRECTORY_RELEASE=${plugin_dir}"
            -Dgearmulator_BUILD_JUCEPLUGIN=OFF -Dgearmulator_COMPONENT_DSPBRIDGE=OFF
    COMMAND "${CMAKE_COMMAND}" --build 88emu/build --config Release --target 88emuClapHeadless --parallel 4
    DEPENDS ${gear_head} ${patches} "${headers}/emu88_module.h" "${headers}/emu88_sc55.h" "${headers}/emu88_mt32.h"
            "${gear}/CMakeLists.txt" "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/stage-88emu.cmake"
    VERBATIM)
add_custom_target(88emuClapHeadless DEPENDS "${plugin}")
add_dependencies(86Box 88emuClapHeadless)
install(FILES "${plugin}" DESTINATION "${CMAKE_INSTALL_DATADIR}/86Box/roms/plugins")
install(FILES "${gear}/LICENSE.md" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/86Box/88emu")

if(TARGET mt32_88emu_tests)
    add_dependencies(mt32_88emu_tests 88emuClapHeadless)
    add_test(NAME Roland.Bundled88emu COMMAND mt32_88emu_tests --scan "${plugin_dir}")
endif()
