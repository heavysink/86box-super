# ctest driver. The H8 opcode tables in src/sound/yamaha/generated are checked
# in, so that building 86Box needs no Python. This makes them again from h8.lst
# with MAME's generator and fails unless they are the committed bytes: after a
# hand edit to a table, or a change to h8.lst whose result was not committed.
#
# Expects PYTHON, CORE (src/sound/yamaha) and OUT_DIR on the command line.
if(NOT PYTHON OR NOT CORE OR NOT OUT_DIR)
    message(FATAL_ERROR "check_h8_tables.cmake needs -D PYTHON= -D CORE= -D OUT_DIR=")
endif()

file(MAKE_DIRECTORY ${OUT_DIR})
foreach(table "o h8" "h h8h" "s20 h8s2000" "s26 h8s2600")
    separate_arguments(table)
    list(GET table 0 variant)
    list(GET table 1 name)
    execute_process(COMMAND ${PYTHON} ${CORE}/mame/cpu/h8/h8make.py ${CORE}/mame/cpu/h8/h8.lst s ${variant} ${OUT_DIR}/${name}.hxx
                    RESULT_VARIABLE rc ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "h8make.py failed for ${name}.hxx (${rc}): ${err}")
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${OUT_DIR}/${name}.hxx ${CORE}/generated/cpu/h8/${name}.hxx
                    RESULT_VARIABLE rc)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "generated/cpu/h8/${name}.hxx is not what h8make.py makes from h8.lst. See src/sound/yamaha/README.86Box.")
    endif()
endforeach()

set(cpu ${CORE}/mame/cpu/h8500)
execute_process(COMMAND ${PYTHON} ${cpu}/h8500make.py ${cpu}/h8500.lst s ${OUT_DIR}/h8500.hxx
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "h8500make.py failed")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${OUT_DIR}/h8500.hxx ${CORE}/generated/cpu/h8500/h8500.hxx
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Regenerate h8500.hxx as described in src/sound/yamaha/README.86Box")
endif()
