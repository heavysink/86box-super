# Roland MT-32 front panel

In a Qt build of 86Box, choose one MIDI output in **Settings → Sound**.
Both backends use the same panel. The selected synth handles all audio and MIDI.
Use the sound card's MIDI interface or enable a standalone MPU-401 for the guest.

## Munt

Choose **Roland → Configure → Synthesizer / sound module**. Scan your ROM
library and select **MT-32 (Old)** or **MT-32 (New)** with **Munt**.
For the default sets, put your matching `MT32_CONTROL.ROM` and `MT32_PCM.ROM` files in
`roms/sound/mt32/` or `roms/sound/mt32_new/`, respectively.
Munt is enabled by default and needs no plugin.

86Box supplies the part and sound editing controls. They read and write the
running synth's temporary patch and master volume, so guest MIDI can change
them too. Sound Group selects one of 17 preset groups. For a custom timbre,
choose a preset group before using Sound. Press Master Volume to return to
Munt's status and message display. The MIDI lamp tracks guest activity during
local edits. A SysEx checksum warning takes priority over the edit screen.
Firmware service modes require 88emu.

## 88emu

With `SOUNDCANVAS=ON`, open **Roland → Configure** and choose
**MT-32 (Old)** or **MT-32 (New)**. Select **Manual / default** firmware for
**88emu**. The old model is experimental. Set **ROM folder** to the parent
of `mt32old` or `mt32new`. The tested 1.07 set in `mt32old` contains
`mt32_1.0.7.ic27.bin`, `mt32_1.0.7.ic26.bin`, `r15179857.ic13.bin` and
`r15449121.ic37.bin`.

Follow the [Linux plugin build instructions](roland-sc55mkii.md#building-the-plugin-on-linux)
to enable the `net.86box.88emu.mt32/2` extension. The firmware scans the
switches and dial and drives the LCD and MIDI Message lamp. Older `/1` plugins
support ordinary panel controls. Stock plugins still play MIDI without a panel.

With the updated plugin, right-click the background and choose **Restart in test
mode** (Part 3 + Volume) or **Restart to show firmware version** (Part 4 +
Rhythm + Master Volume). These commands restart the synth and discard its
temporary edits. The plugin holds the switches through the power-on scan
and releases them automatically. To resume playback, use **Tools → Sound →
MIDI output device → Restart device**. Both modes were tested with 1.07.

## Using the panel

Click a button and turn **Select / Volume** while the VM runs. With the
panel focused, the following keys also work.

| Keys | Function |
| --- | --- |
| 1–5, R | Select a part or the rhythm section |
| G, S | Select sound group or sound within the group |
| V | Adjust the selected part's volume |
| M | Return to master volume |
| ↑, ↓ | Turn the dial |

Right-click a switch to [hold it](roland-modules.md#holding-several-buttons).
Right-click the background for **Follow main window**, **LCD only** and **Always on top**.
Closing the panel leaves playback running. Reopen it under **Tools → Sound →
Show MIDI synthesizer panel**.
