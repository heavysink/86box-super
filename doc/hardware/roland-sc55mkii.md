# Roland SC-55mkII front panel

Use a Qt build of 86Box with `SOUNDCANVAS=ON` and the panel-enabled
88emu headless CLAP plugin described below. Use the
[Roland ROM Manager](roland-modules.md#roland-rom-manager) to scan and select
**SC-55mkII** with the **88emu** engine.

For manual setup, in **Settings → Sound**, select
**Roland → Configure**, show manual options, select **SC-55mkII** with
**88emu**, and set **ROM folder** to the parent of
your `sc55mk2` directory. The tested directory contains these files.

- `r00233567_control.bin`
- `r15199858_main_mcu.bin`
- `r15209359_pcm_1.bin`
- `r15279813_pcm_2.bin`

For guest playback, use the sound card's MIDI interface or enable a standalone
MPU-401. Avoid overlapping I/O ports.

## Using the panel

The panel opens below the guest when space allows. Right-click it to toggle
**Follow main window**, **LCD only**, or **Always on top**. The attached panel
hides during fullscreen. Wayland compositors control window placement.

Closing the panel leaves the synth running. Use **Tools → Sound → Show MIDI
synthesizer panel** to reopen it. The VM remembers visibility and layout
under `[MIDI LCD]`. The dial controls this synth's output for the current
session. Power controls the emulated module's standby state.

Click or hold a switch, or use these keys while the panel has focus.
The emulated firmware processes the switches and drives the LCD and lamps.
It needs the VM to be running to respond.

| Switch | Key or left / right keys |
| --- | --- |
| Power, All, Mute | Q, W, E |
| Part | R / T |
| Instrument | Y / U |
| Level | P / [ |
| Pan | D / F |
| Reverb | G / H |
| Chorus | J / K |
| Key Shift | I / O |
| MIDI channel | A / S |

## Building the plugin on Linux

The stock headless plugin still plays MIDI. If the plugin lacks the optional
`net.86box.88emu.sc55/1` extension, 86Box logs why the panel is unavailable.
The panel uses the extension to read the LCD and lamps and send the button
mask. Both calls run on the synth render thread.

This build enables the SC-55mkII, [MT-32](roland-mt32.md) and
[SC-88 family](roland-modules.md#sc-88-sc-88pro-sc-8820-and-sc-8850) panels. Start in the 86Box source directory with a fresh Gearmulator checkout
alongside it.

```sh
box=$PWD
git clone https://github.com/dsp56300/gearmulator.git ../gearmulator
cd ../gearmulator
git checkout ad02e303ac2a390243de8136ef15ba2b14eba2b9
git submodule update --init --recursive --depth 1 \
    source/cpu/dsp56300 source/cpu/mc68k source/3rdparty/cpp-terminal \
    source/3rdparty/lunasvg source/3rdparty/freetype source/3rdparty/RmlUi \
    source/3rdparty/clap-juce-extensions
git apply "$box/tools/88emu-sc55mkii.diff"
git apply "$box/tools/88emu-mt32.diff"
git apply "$box/tools/88emu-sc88.diff"
git apply "$box/tools/88emu-modules.diff"
cp "$box/src/sound/clap/emu88_module.h" source/ronaldo/88emu/88lib/
cp "$box/src/sound/clap/emu88_sc55.h" source/ronaldo/88emu/88emuClapHeadless/
cp "$box/src/sound/clap/emu88_mt32.h" source/ronaldo/88emu/88emuClapHeadless/
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -Dgearmulator_BUILD_JUCEPLUGIN=OFF -Dgearmulator_COMPONENT_DSPBRIDGE=OFF \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build --target 88emuClapHeadless
```

Place `build/source/ronaldo/88emu/88emuClapHeadless/88emuClapHeadless.clap`
in `roms/plugins/` beside the 86Box executable. Standard CLAP locations take
precedence, so check for another copy there if audio works but the panel is
unavailable. The standalone 88emuPlayer executable is separate from the plugin.
