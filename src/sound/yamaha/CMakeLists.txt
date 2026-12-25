# Yamaha DB50XG / DB60XG / MU50 synthesizer core: the H8 and SWP00 from MAME on a
# small stand-in for MAME's own core. See README.86Box.
add_library(yamaha_xg STATIC
    compat/emu.cpp
    mame/emu/attotime.cpp
    mame/cpu/h8/h8.cpp
    mame/cpu/h8/h8h.cpp
    mame/cpu/h8/h83002.cpp
    mame/cpu/h8/h83003.cpp
    mame/cpu/h8/h8_adc.cpp
    mame/cpu/h8/h8_dma.cpp
    mame/cpu/h8/h8_dtc.cpp
    mame/cpu/h8/h8_intc.cpp
    mame/cpu/h8/h8_port.cpp
    mame/cpu/h8/h8_sci.cpp
    mame/cpu/h8/h8_timer16.cpp
    mame/cpu/h8/h8_watchdog.cpp
    mame/sound/swp00.cpp
    mame/video/hd44780.cpp
    board.cpp
    mu50.cpp
    midi_serial.cpp
    yamaha_xg.cpp)

# Private, and ahead of 86Box's own folders: these headers reuse MAME's names
# (emu.h, device_t and others). 86Box code includes only yamaha_xg.h, by path.
target_include_directories(yamaha_xg BEFORE PRIVATE . compat mame mame/emu generated)
target_compile_features(yamaha_xg PRIVATE cxx_std_20)
# MAME's swp00.cpp compares signed with unsigned in three places; its files stay as they are.
target_compile_options(yamaha_xg PRIVATE -Wno-sign-compare)
target_link_libraries(yamaha_xg PRIVATE rom_sha256)
