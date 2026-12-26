# Yamaha XG synthesizers use MAME's H8, SWP00 and SWP30 with a small stand-in core. See README.86Box.
add_library(yamaha_xg STATIC
    compat/emu.cpp
    mame/emu/attotime.cpp
    mame/cpu/h8/h8.cpp
    mame/cpu/h8/h8h.cpp
    mame/cpu/h8/h83002.cpp
    mame/cpu/h8/h83003.cpp
    mame/cpu/h8/h8s2000.cpp
    mame/cpu/h8/h8s2600.cpp
    mame/cpu/h8/h8s2655.cpp
    mame/cpu/h8/h8_adc.cpp
    mame/cpu/h8/h8_dma.cpp
    mame/cpu/h8/h8_dtc.cpp
    mame/cpu/h8/h8_intc.cpp
    mame/cpu/h8/h8_port.cpp
    mame/cpu/h8/h8_sci.cpp
    mame/cpu/h8/h8_timer8.cpp
    mame/cpu/h8/h8_timer16.cpp
    mame/cpu/h8/h8_watchdog.cpp
    mame/sound/gew.cpp
    mame/sound/multipcm.cpp
    mu5.cpp
    mu15.cpp
    mame/cpu/h8/swx00.cpp
    mame/sound/swx00.cpp
    tg100.cpp
    fb01.cpp
    mame/cpu/h8500/h8500.cpp
    mame/cpu/h8500/h8520.cpp
    mame/cpu/h8500/h8500_frt.cpp
    mame/cpu/h8500/h8500_intc.cpp
    mame/sound/swp00.cpp
    mame/sound/swp30.cpp
    mame/video/hd44780.cpp
    board.cpp
    mu50.cpp
    mu90.cpp
    mu100.cpp
    midi_serial.cpp
    yamaha_xg.cpp)

# Private, and ahead of 86Box's own folders: these headers reuse MAME's names
# (emu.h, device_t and others). 86Box code includes only yamaha_xg.h, by path.
target_include_directories(yamaha_xg BEFORE PRIVATE . compat mame mame/emu generated)
target_compile_features(yamaha_xg PRIVATE cxx_std_20)
# MAME's swp00.cpp compares signed with unsigned in three places; its files stay as they are.
target_compile_options(yamaha_xg PRIVATE -Wno-sign-compare)
# In swp30.cpp some variables are only used by the recompiler's code, which is compiled out here.
set_source_files_properties(mame/sound/swp30.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-variable;-Wno-unused-but-set-variable")
target_link_libraries(yamaha_xg PRIVATE rom_sha256 ymfm)
