# Roland SC-55, SC-155mkII, JV-880 and MC-80EX

## Roland ROM Manager

In the Qt interface, open **Settings → Sound → MIDI → Roland ROM Manager**.
Browse to a local folder containing your raw ROM dumps, click **Scan**, select
a ready row and click **Use selected ROMs**. This remembers the scan folder
in the global configuration file, including one specified with `--global`.
On first use, the manager looks for `sound/roland` under the configured ROM
roots in search order, including `-R` paths.

You can switch MIDI outputs and return to a pending selection. Save Settings
to apply the active output's ROM folder and any 88emu gain edits to this VM.
Canceling Settings discards the pending edits and keeps the scan folder.

The scan reads files recursively and checks sizes and SHA-256 hashes.
It skips symbolic links and leaves all files in place. Keep the library
outside source checkouts and extract archives before scanning. The manager
excludes the packaged MT-32 and CM-32L/LN sets. Their setup stays unchanged.

- **Native** needs the documented filenames together in one folder per set.
  Each matching folder has its own row. The [SCC-1 and SCC-1A](roland-scc1.md#rom-installation)
  use the ISA SCC-1 output. The other native models are listed below.
- **88emu** uses the smallest folder containing the required chips. If chips
  are shared, this can be a parent folder. The manager checks the plugin's
  six-level search depth and 50,000-entry limit for each candidate folder.
  It skips folders where a conflicting named dump or a linked directory
  could override the verified files. Keep different revisions separate.
  For SC-55, the manager pairs the program and internal ROMs for v1.00,
  v1.10, v1.20, v1.21 and v2.00. Versions 1.20 and 1.21 share an internal
  ROM. CM-300/SCC-1 v1.10 and v1.20 share theirs. SCC-1A uses v1.30.
  These rows require a compatible
  [headless CLAP plugin](roland-sc55mkii.md#building-the-plugin-on-linux).
  Use manual configuration for other layouts or revisions supported by the plugin.

A ROM folder must fit on one line in 511 UTF-8 bytes. For 88emu, avoid
`:` on Linux and macOS or `;` on Windows. The plugin treats those characters
as separators between search paths.

## MC-80EX with VE-GS Pro

Choose **MC-80EX (VE-GS Pro)** in the ROM Manager or select it under
**Roland synthesizers (88emu CLAP)**. This needs `SOUNDCANVAS=ON` and
a [headless 88emu plugin](roland-sc55mkii.md#building-the-plugin-on-linux)
with both VE-GS Pro MIDI ports. Supply your own files in a private folder.

```text
vegspro/vegspro_control.bin
vegspro/vegspro_wave0.bin
vegspro/vegspro_wave1.bin
vegspro/vegspro_wave2.bin
mc80/MITK1.ROM              (optional, MC-80 v1.15 demo only)
```

The two **VE-GS Pro** choices use the same sound board. The standalone
choice plays guest MIDI without the sequencer. With MC-80EX selected,
use **Tools → Sound → Show MIDI synthesizer panel** if the panel is hidden. Live MIDI
passes through both ports even with the transport stopped. The existing
Roland serial port selector chooses A or B. A running VM supplies the clock.

- **Demo** uses F6 on Song Play, or **Tools → F3 MIDI → F6 ExpBrd → F6 Demo**.
  If the panel cannot find the flash beside the sound ROMs or under
  `mc80/`, it asks for the file. The reader verifies the exact v1.15 image
  before decoding the embedded song. The tempo assumes a 24 kHz clock.
  F5 stops the demo on the board page. F2 and F3 send GM On and GS Reset.
- **Select** or F1 loads a Standard MIDI File. Use Play, Stop, Top, Bwd,
  Fwd, End and Repeat. The first press of each Mark Jump key stores a
  position. Press again to jump there, or latch Shift to replace the mark.
- **Tempo**, **Transpose**, or F3 (measure) selects the value to change with
  the wheel, Inc/Dec or digits and Enter. Tap sets tempo. F4 restores the
  song tempo. Transposition excludes channel 10.
- **Track 1–16** toggles playback mute by channel on both ports. Latch
  Shift to select without muting. Solo and Minus One use that selection.
- **Rec** starts a new take of incoming guest MIDI at the current tempo.
  Stop, then press F2 to save it as a format 0 MIDI file. The asterisk
  marks unsaved data. Save before resetting the VM, switching devices or
  quitting. Tools → F1 discards the current song after confirmation.

86Box implements the panel and sequencer in host code. The SH-1 internal
ROM is missing, so the original OS does not boot. The VE-GS Pro runs through
88emu. Host MIDI files provide storage without a floppy. The reader supports
format 0 and 1 with PPQN timing, up to 8 MiB, 256 tracks and 200,000 events.
Use ports 0 and 1 and complete SysEx messages of at most 8192 bytes.
The transport uses 480 PPQN and four beats per displayed measure. Seeking
restores tempo and releases notes. Start from Top to replay instrument setup.
Recording follows 10 ms audio blocks. Pattern, phrase sequencing and
arpeggiation are unavailable.

### MC-80EX floppy drive

Click the slot below the transport, press **D**, or use **Tools → F5 Disk**.
The drive is separate from the PC's floppy controller. It works with raw
`.img` and `.ima` images using the standard 720 KB (2DD) and 1.44 MB (2HD)
FAT12 layouts. It does not model the controller or mechanical timing.

1. Choose a size and **New** to create a formatted disk under a new name,
   or **Insert** an existing image. Existing disks start write-protected.
   The panel shows remaining space, lock status and a disk activity light.
2. Clear **Write protect** to **Import song** from the host or **Save take**
   after recording. Files are added to the root directory using a new
   eight-character or shorter name. Recordings use format 0 MIDI.
   **Format** erases the entire inserted image after confirmation.
3. Select a disk song and choose **Load**, or double-click it for
   **Quick Play**. Songs in folders appear with their DOS short paths.
   MIDI files and the 480 PPQN MC-80 SV02 subset found in IC5 are supported.
   Other SVQ layouts and saving as SVQ are unsupported.
4. **Chain Play** opens the same utility. Select songs and click **Add** in
   playback order. Drag to reorder, then **Play chain**. **Top** rewinds
   the chain and **Repeat** loops it. A chain can contain up to 100 entries,
   8 MiB and 200,000 decoded events. Playback uses an in-memory copy so
   the audio thread never waits for disk access.

Ejecting clears the editable list. Already loaded songs keep playing.
Avoid writing to the same image from another program or the guest PC.
If another program changes it, eject and reinsert to pick up the changes.

See the [Roland manual](https://www.roland.com/RolandComSite/media/pl/media/pdf/MC-80.pdf),
particularly pages 91–93 for the expansion board.

## Manual setup for native modules

In **Settings → Sound**, choose the model and firmware version under **MIDI output
device**. Open its configuration and set **ROM folder** to the directory
containing that model's files. With the folder blank, 86Box searches the
paths below under the configured ROM roots. Each chip must match the named
revision by size and SHA-256. Supply raw chip dumps with the
filenames below. The engine handles wave ROM address and data wiring.

These external modules use the bundled Nuked-SC55 engine with the existing
`SCC1=ON` build option. They need no CLAP plugin. Send guest MIDI through
a sound card's MIDI port or enable a standalone MPU-401. Only the
[ISA SCC-1](roland-scc1.md) forces the independent MPU-401.

These modules run on the PC emulation thread. In a release build on a Core
i7-12700K, each 10 ms of emulated time took about 0.6 ms of idle synth work
for the SC-55 or JV-880 and 1.1 ms for the SC-155mkII. If the VM runs below
100% speed or audio crackles, try a slower emulated CPU.

## SC-55 v1.21

Default folder `sound/roland/sc55/`

- `roland_r15199778_6435328a97f.ic30`
- `roland_r15209363.ic23`
- `roland-gss.a_r15209276.ic28`
- `roland-gss.b_r15209277.ic27`
- `roland-gss.c_r15209281.ic26`

## SC-155mkII v1.01

Default folder `sound/roland/sc155mk2/`. This model shares the SC-55mkII
ROMs and also runs the secondary MCU firmware.

- `r15199858_main_mcu.bin`
- `r00233567_control.bin`
- `r15199880_secondary_mcu.bin`
- `r15209359_pcm_1.bin`
- `r15279813_pcm_2.bin`

Both Sound Canvas panels use the [SC-55mkII controls](roland-sc55mkii.md#using-the-panel).
Wait for the startup animation to finish. On the SC-155mkII, use **Part Sel**
(C) to switch between parts 1–8 and 9–16. Keys 1–8 select a part in that bank.
Use **Level** (V) or **Pan** (B) to change what the faders adjust. The ninth
fader controls all parts. **User** and **Inst Call** use Z and X. The volume
dial scales the host output independently of the faders.

## JV-880 v1.0.1

Default folder `sound/roland/jv880/`

- `jv880_rom1.bin`
- `jv880_rom2_1.0.1.bin`
- `jv880_waverom1.bin`
- `jv880_waverom2.bin`

The JV-880 uses its own patches and performances. For General MIDI or GS
game scores, choose a Sound Canvas. A new VM starts with **I-01 Syn Lead**.
The JV-880 runs its firmware startup checks before accepting MIDI. On the
same i7-12700K, this paused emulation for about 0.6 seconds on restart
and 0.8 seconds on first use, including factory initialization.

The JV-880 mix reserves 18 dB of headroom for loud passages across all
eight parts. If you used an earlier build, check your playback volume.

Use the instrument's write function to store edits in internal memory.
86Box saves the 32 KiB memory to the VM's `nvr/jv880.nvr` when the device
closes normally. Back up this file while the VM is closed. Only a missing
file triggers automatic factory initialization. If the file is unreadable,
the wrong size, or rejected by the firmware, restore a backup.

Use a writable VM folder. 86Box requests owner-only access for new saves
and recovery copies and preserves existing permissions where supported.
On shared or removable drives, the share or mount settings may let other
users read these files. An unchanged session leaves the save alone. The
empty `jv880.nvr.lock` coordinates writers and can stay in the folder.

On drives without exclusive rename or hard links, the first save writes
directly to a newly created file. If interrupted, check for a complete
32 KiB `jv880.nvr.recovery-*` copy before reopening the VM.

If another session changes the save, 86Box keeps it and names a separate
`jv880.nvr.recovery-*` file containing your edits. If the synthesizer stops
with a runtime error, 86Box also tries to save changed memory to a separate
recovery file and leaves `jv880.nvr` untouched. The error dialog names the
file. A failure can interrupt a patch write, so check the recovered patches
in a separate VM before replacing your last good save.

An old `jv880.nvr.tmp` also stays untouched. To recover, close all sessions,
back up both files and copy the desired complete 32 KiB file to `jv880.nvr`
before reopening.

| Control | Key |
| --- | --- |
| Cursor, Value | Left / Right, Up / Down |
| Tone Select, Mute, Data, Monitor | T, M, D, N |
| Compare, Enter, Utility, Preview | C, Return, U, V |
| Patch / Perform, Edit, System, Rhythm | P, E, S, R |

## Qt panel

The running firmware drives the display. Right-click for **LCD only**,
**Follow main window** and **Always on top**. Closing the panel keeps the
synth running. Reopen it with **Tools → Sound → Show MIDI synthesizer panel**.
