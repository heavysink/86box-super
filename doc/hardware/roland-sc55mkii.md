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

The panel opens below the guest when space allows. Right-click the background to toggle
**Follow main window**, **LCD only**, or **Always on top**. The attached panel
hides during fullscreen. Wayland compositors control window placement.

Closing the panel leaves the synth running. Use **Tools → Sound → Show MIDI
synthesizer panel** to reopen it. The VM remembers visibility and layout
under `[MIDI LCD]`. The dial controls this synth's output for the current
session. Power controls the emulated module's standby state.

Right-click a switch to [hold it](roland-modules.md#holding-several-buttons)
while clicking another. You can also use these keys while the panel has focus.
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

Native Linux builds from Git include the panel-enabled 88emu CLAP plugin
when `SOUNDCANVAS` is enabled. Configure 86Box normally. The first configure
uses Git to fetch the pinned Gearmulator submodule and the dependencies
needed by its headless target. For an offline build, populate those submodules
before configuring. The build applies the 86Box patches to a private copy
under the build directory and leaves the submodule clean.

```sh
cmake -S . -B build --preset development -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --target 86Box
DESTDIR="$PWD/package" cmake --install build
```

The build places `88emuClapHeadless.clap` in `build/src/roms/plugins/`.
The example stages the plugin in `package/usr/share/86Box/roms/plugins/`
and the Gearmulator GPLv3 license in `package/usr/share/licenses/86Box/88emu/`.
A normal installation under `/usr` or `/usr/local` needs no `CLAP_PATH`.
With a custom install prefix, include its `share` directory in `XDG_DATA_DIRS`.
Roland firmware and the standalone 88emuPlayer are separate.

Use `-DBUNDLE_88EMU=OFF` to keep external CLAP support without fetching or
building Gearmulator. Source archives without the submodule default to this
mode. Standard CLAP locations and user ROM directories can take precedence
over the system installation. Check for older copies if panels are missing.
