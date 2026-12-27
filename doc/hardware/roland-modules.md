# Roland MIDI modules and front panels

## Roland ROM Manager

In **Settings → Sound → MIDI**, choose **Roland** for MIDI output and click
**Configure**. Choose a **ROM location**
containing your raw dumps and click **Scan**. Choose a device type, model
and firmware. **Automatic** prefers a verified native or Munt set, followed
by 88emu and Sound Canvas CLAP. Use **Engine** to override the choice or
select a different folder. **Scan folder** means the files are directly in the
selected ROM location. Click **OK** to remember the scan folder
in the global configuration file, including one specified with `--global`.
On first use, the manager looks for `sound/roland` under the configured ROM
roots in search order, including `-R` paths.

Choose **Synthesizer / sound module** for external modules and MC-80EX,
**Wavetable daughterboard** for SCB-55 or **MIDI card** for an ISA SCC-1.
Only the card provides its own MPU-401. Configure its address and IRQ here.
Modules with a supported panel use **Tools → Sound → Show MIDI synthesizer panel**.
The daughterboard and card have no front panel.

Use **Show manual, unavailable and sound-only options** to select
**Manual / default** firmware and enter a readable ROM folder directly.
A blank folder uses the engine defaults. The 88emu sound-only SCC-1A
option has no MPU-401 and needs a separate MIDI interface.
Reopening Configure in the same Settings session reuses the last scan.
Click **Scan** after changing the library. Save Settings to apply the active device to this VM.
Canceling Settings discards the pending edits and keeps the scan folder.

The scan reads files recursively and checks sizes and SHA-256 hashes.
It skips symbolic links and leaves all files in place. Keep the library
outside source checkouts and extract archives before scanning.

- **Munt** identifies MT-32 (Old), MT-32 (New), CM-32L and CM-32LN by
  content. Supply complete PCM images. MT-32 Old accepts a combined control
  image or a matching pair of halves. Both generations can share one PCM
  anywhere under the scan root. Packaged ROMs remain available under **Packaged ROMs**.

- **Native** needs the documented filenames together in one folder per set.
  Choose between matching folders under **Engine**. The [SCC-1 and SCC-1A](roland-scc1.md#rom-installation)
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

## SC-88, SC-88Pro, SC-8820 and SC-8850

Select the model under **Synthesizer / sound module** with the **88emu**
engine. Use a Qt build with `SOUNDCANVAS=ON` and the
[panel-enabled plugin](roland-sc55mkii.md#building-the-plugin-on-linux)
built with `88emu-sc88.diff`. The SC-8850 panel also requires
`88emu-modules.diff`. Update 86Box and the plugin together. With the earlier
SC-88 preview plugin, the SC-8850 still plays MIDI but its panel is unavailable. Open **Tools → Sound → Show MIDI synthesizer panel**.

Click a button or hover over it to see its keyboard shortcut. Hold keys
to press several buttons together. VOLUME adjusts the host output gain.
Right-click the background for **LCD only** on models with a display.

### Holding several buttons

Right-click a switch to keep it pressed. A cyan outline marks each
held switch. Right-click it again to release it. You can hold several
switches, including a dial’s push switch, while you left-click others.
For example, on the SC-8850, right-click **SHIFT**, click **EDIT** to
select the demo screen, then right-click **SHIFT** again.

**Esc** clears all holds. With no holds, it keeps its usual assignment
such as **EXIT**. Opening the panel menu, hiding the panel or switching
windows also clears holds. The firmware handles timing and repeat rates.
These controls apply to the shared synth panels, including the MT-32
and SC-55mkII. The MC-80 sequencer uses separate controls.

- **SC-88 and SC-88Pro** share the character display and level meters.
  R/T select the part, Y/U select the instrument, and L presses PREVIEW.
  Use 1/2 for SC-55 MAP and EQ on the SC-88 or SC-55 MAP and SC-88 MAP
  on the Pro. Use 3 for USER INST and 4 for SELECT. Z/X, C/V and B/N
  adjust the three parameters shown for the selected mode. The lower
  panel shows USER INST, SELECT and the three pairs of edit buttons.
  On the SC-88Pro, the orange strip identifies the EFX functions. The
  EFX lamp turns amber when the green and red indicators are both active.
- **SC-8820** has indicators only. I changes the instrument map and P
  presses PREVIEW. The PART A and PART B lamps sit in the center of the
  panel, between INST MAP and VOLUME. The PART B lamps also indicate
  the selected map.
- **SC-8850** uses its 160 × 64 graphic display. Left/Right select parts.
  Turn VALUE by dragging, scrolling or pressing Up/Down. Use Space or
  PUSH to press the encoder. F1–F4 and INST MAP sit below the display.
  The four function buttons follow the labels on the display.
  Hold Shift for secondary functions. P presses PREVIEW.

The panel reads the running firmware. Pausing the VM also pauses display
and switch processing. Mains switches shown on the faceplates are decorative.

## MC-80EX with VE-GS Pro

Choose **MC-80EX** with the **88emu** engine. This needs `SOUNDCANVAS=ON` and
a [headless 88emu plugin](roland-sc55mkii.md#building-the-plugin-on-linux)
with both VE-GS Pro MIDI ports. Supply your own files in a private folder.

```text
vegspro/vegspro_control.bin
vegspro/vegspro_wave0.bin
vegspro/vegspro_wave1.bin
vegspro/vegspro_wave2.bin
mc80/MITK1.ROM              (optional, MC-80 v1.15 demo and firmware mode)
```

The VE-GS Pro board is part of MC-80EX. Existing VMs using the standalone
board retain their original setting until you choose another model.
With MC-80EX selected,
use **Tools → Sound → Show MIDI synthesizer panel** if the panel is hidden. The default host sequencer
passes live MIDI through both ports even with the transport stopped. The existing
Roland serial port selector chooses A or B. A running VM supplies the clock.
A VM reset keeps the expansion output level shown on the dial. It still
discards unsaved recordings and unexported firmware disk changes.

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
- **Track 1–16** toggles playback mute by channel on both ports, including
  program changes, controllers and pitch bend. Live input and SysEx still
  pass through. Latch Shift to select without muting. Solo and Minus One
  use that selection. **Stop** releases sustain even if the song sent
  only a pedal message on that channel.
- **Rec** starts a new take of incoming guest MIDI at the current tempo.
  Stop, then press F2 to save it as a format 0 MIDI file. The asterisk
  marks unsaved data. Save before resetting the VM, switching devices or
  quitting. Tools → F1 discards the current song after confirmation.

The VE-GS Pro runs through 88emu in both modes. In host mode,
MIDI files provide storage without a floppy. The reader supports
format 0 and 1 with PPQN timing, up to 8 MiB, 256 tracks and 200,000 events.
Use ports 0 and 1 and complete SysEx messages of at most 8192 bytes.
The transport uses 480 PPQN and four beats per displayed measure. Seeking
restores tempo and releases notes. Start from Top to replay instrument setup.
Recording follows 10 ms audio blocks. Pattern, phrase sequencing and
arpeggiation are unavailable.

### Experimental IC5 firmware mode

Press **Boot IC5** on the full panel to run your own unmodified MC-80
v1.15 flash. 86Box looks for `MITK1.ROM` in the configured ROM folder
and the same `mc80/` locations as Demo. It prompts for the file if needed
and checks the size and SHA-256 before execution. Other revisions are
unsupported. No separate Python, MIDI driver or audio process is needed.

* The LCD and transport now run from IC5. Click the floppy slot or press
  **D** to insert a raw 720 or 1440 KiB image. If the host FAT12 check
  fails, **Cancel** is the default. A nonstandard disk may still work,
  but a damaged file chain can stop IC5 and cost you the current song.
  Save and export before choosing **Yes** to try the image.
* Allow a moment for drive detection. Use **Select**, the cursor buttons
  and **Play** for Quick Play, or **F6** to load a song. You can also
  enter the song number and press **Enter**, then **F6** to load it.
  Use **Sequencer** to return to Song Play.
  With no song selected, **Play** leaves the list open. This behavior is
  inferred because the corresponding IC3 data is unavailable.
* In **Tools → F5 Disk Utility**, press **Enter** to dismiss the message
  if Copy, Delete or Move finds no floppy or no files. The disk stays
  unchanged. To erase the mounted copy and create a fresh FAT12 disk,
  choose **F6 Menu → F4 Format** and follow the prompts. Formatting
  preserves the song in sequencer memory. Press **Exit**, then
  **Sequencer** to return to Song Play.
* Guest port A channel messages go through the recording track. Port B,
  SysEx and other system messages bypass the recording track. They keep
  their place in the guest MIDI stream, even when IC5 needs several audio
  blocks to process an earlier note. **Rec**, then **Play** starts the
  usual one-measure count-in. Use **Stop**, **Top** and **Play** to
  listen to the take. During count-in and recording, every page ignores
  **Pattern** to protect the take. Pattern Play is available in record
  standby and after **Stop**.
* The **Value** wheel sends one Inc or Dec press every 50 ms so IC5 can
  register each step. Pressing another panel key cancels pending wheel
  steps. A fast turn leaves **Stop** available.
* **MIDI test** runs IC5's TEST 3 in a separate session. It simulates
  connecting and removing a loopback cable on each port and checks the
  firmware's responses. It leaves the current song and floppy alone.
  This checks the diagnostic logic only. It sends no external MIDI.
* **Use host** leaves firmware mode after confirmation. Export changes
  before leaving, resetting the VM, changing MIDI devices or quitting.
  Switching modes releases held notes and sustain on both ports before
  the first MIDI message in the new mode.
  Reopening the LCD alone preserves the running sequencer.

#### Saving and exporting a recording

**Saving in IC5 updates a disk image in memory. Export the image to keep it
after the VM closes.** The original image stays unchanged.

1. Insert a formatted image, stop recording and return to Song Play.
2. Press **F5**, then **F6** to select MC-80 format. Follow the prompts
   to confirm the filename and destination. Wait for **Completed!** before
   exporting, especially on long takes.
3. Click **Export floppy** and choose a new filename. 86Box writes and
   flushes a temporary file before renaming it. Existing files are protected.
4. Check that **FD • UNSAVED COPY** has cleared before ejecting. If an
   export fails, keep IC5 running, check free space and folder permissions,
   then retry. If IC5 wrote more data during export, export again under a
   new name to keep the latest changes.

#### Playing two-port songs

If both parts play on port A, check **Track Info → Out**. IC5 v1.15
routes by track and ignored MIDI port markers in the tested files.

| File | How to preserve both parts |
| --- | --- |
| Format 0 MIDI, including host **F2** saves | Use host playback to honor port changes within a track. IC5 loads both parts onto track 1. |
| MIDI saved with **Disk Utility → Save take** using port B | The host writes format 1 with a tempo track and separate A and B parts. Assign track 2 to output 2 in IC5 as described below. |
| MC-80 SVQ | Both players read the saved track mutes and output assignments independently of MIDI channel numbers. |

1. Use **Select → F6** to load the format 1 recording. IC5 may ask you
   to confirm replacing the song in memory. Save any work first.
2. From Song Play press **F6 (Track Info)**. Leave track 1 on **Out 1**.
   Select track 2, move to **Out** and choose **2** for VE-GS Pro group B.
3. Press **Sequencer**, then **Play** to check both parts. To keep the
   routing for Quick Play, [save as SVQ and export the floppy](#saving-and-exporting-a-recording).

See pages 16 and 18 of the [Roland manual](https://www.roland.com/RolandComSite/media/pl/media/pdf/MC-80.pdf)
for Track Info and Standard MIDI Files.

#### Firmware timing and limits

The HD6437021 internal ROM is still missing. The native C++ interpreter
implements the SH-1 instructions and inferred IC3 services needed by the
tested paths. It runs nine cooperative task contexts and clocks the timer
from the 48 kHz audio stream at an inferred 1 kHz. IC5 registers a
1,024-word MIDI input buffer and two 64-word output buffers in RAM.
The emulator drains output immediately. UART timing and receive callback
dispatch remain unmodeled. Disk DMA completes synchronously.
The v1.15 service menu's memory viewer displays `FF` for unmapped bytes.
This placeholder does not establish the contents of the missing IC3 ROM.

Long loads and saves used to halt with `Scheduler stalled` or
`Instruction limit`. IC5 tasks now keep their CPU state and resume in
the next audio block. The watchdog gives IC5 one billion instructions
for long operations such as Quantize. The counter resets when IC5 goes
idle or finishes a disk transfer. With 480-frame audio blocks, a runaway
task can take about 20 seconds to stop.

The IC5 clock and queued input can pause during an edit or transfer
while VE-GS Pro keeps rendering. Port A can queue 1,024 channel messages.
The queue for port B, SysEx and other bypass messages holds 4,096 events.
If a queue overflows, IC5 continues the disk operation. The emulator drops
new input until the backlog drains, then releases sustain and held notes
on both ports. Pause guest playback during long transfers if every live
message matters.

Unsupported operations stop this mode with a diagnostic.
You can still export the disk, which may contain an incomplete save.
Keep the original. Pattern, phrase, arpeggiator and chain functions,
the expansion board handshake, physical timings and the full switch
matrix have not been validated against a real unit.

### Host sequencer floppy drive

Click the slot below the transport, press **D**, or use **Tools → F5 Disk**.
The drive is separate from the PC's floppy controller. It works with raw
`.img` and `.ima` images using the standard 720 KB (2DD) and 1.44 MB (2HD)
FAT12 layouts. It does not model the controller or mechanical timing.

1. Choose a size and **New** to create a formatted disk under a new name,
   or **Insert** an existing image. Existing disks start write-protected.
   The panel shows remaining space, lock status and a disk activity light.
2. Clear **Write protect** to **Import song** from the host or **Save take**
   after recording. Files are added to the root directory using a new
   eight-character or shorter name. Port A alone uses format 0. See
   [Playing two-port songs](#playing-two-port-songs) for port B.
   Imported files keep their original format.
   **Format** erases the entire inserted image after confirmation.
3. Select a disk song and choose **Load**, or double-click it for
   **Quick Play**. Songs in folders appear with their DOS short paths.
   MIDI files and the 480 PPQN MC-80 SV02 subset found in IC5 are supported,
   including polyphonic key pressure and channel pressure.
   Other SVQ layouts and saving as SVQ are unsupported.
4. **Chain Play** opens the same utility. Select songs and click **Add** in
   playback order. Drag to reorder, then **Play chain**. **Top** rewinds
   the chain and **Repeat** loops it. A chain can contain up to 100 entries,
   8 MiB and 200,000 decoded events. Playback uses an in-memory copy.
   A short entry can start in the same audio block where the preceding
   song ends. Each block processes
   up to 1,024 song events and 100 transitions so a repeating chain of
   zero-length songs cannot stall the audio thread.

Ejecting clears the editable list. Already loaded songs keep playing.
Avoid writing to the same image from another program or the guest PC.
If another program changes it, eject and reinsert to pick up the changes.

See the [Roland manual](https://www.roland.com/RolandComSite/media/pl/media/pdf/MC-80.pdf),
particularly pages 91–93 for the expansion board.

### Checking the MC-80EX fixes

The [MC-80EX tests](../../tests/qt/mc80_test.cpp) run in the Qt panel
test executable. With a Qt build configured in `build` using
`BUILD_TESTING=ON` and `SOUNDCANVAS=ON`, run these commands from the
repository root. Set `ROLAND_ROM_DIR` to the parent of `mc80/`.

```sh
cmake --build build --target sc55_panel_tests
export ROLAND_ROM_DIR="$HOME/.local/share/86Box/roms/sound/roland"
(cd build && GTEST_FILTER='Mc80*.*' ctest -V -R '^Sc55Panel$')
```

Check the Google Test summary for skipped tests. The `Mc80` and
`Mc80Disk` suites run without a ROM. The `Mc80Rom` suite checks the
v1.15 image before running the firmware and skips if the file is absent.
It exercises empty-drive Play, numeric song selection, empty Disk Utility
lists, record standby, Quantize on a 4,500-note take, Pattern on the
Tempo and Arpeggio pages, the memory viewer, mode changes, MIDI ordering,
overflow recovery, wheel input and the floppy warning. Quick Play checks
an 11-byte GS Reset and a 100-byte SysEx message byte for byte.
The format test checks that a take survives formatting both floppy sizes
and can be saved and read back. The disk test saves a 256-note recording
and checks a 1,024-note two-port song through MIDI load, SVQ save and
Quick Play while deliberately filling the input buffer during saves.

Separate local checks loaded a 32,768-note MIDI file, reopened a
4,096-note recording and retried an export after a forced short write.
These are tested examples. Maximum song capacity depends on the firmware
and the data in the song.

## Manual setup for native modules

In **Roland → Configure**, show manual options, choose the native model
and firmware version, and set **ROM folder** to the directory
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
The faders start in **Level** mode. Press B for **Pan** or V to return to
**Level**. Pressing the active mode again disables the faders. The ninth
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

The running firmware drives the display. On push dials, click the center
to press the switch and drag the rim to turn the knob. On the JV-880,
VOLUME controls output level and DATA changes the selected value.
The keyboard illustrations, ports, card slots and unassigned switches
are visual references. Hover over a working control for its name and
any keyboard shortcut.

Right-click the background for **LCD only**, **Follow main window** and **Always on top**.
With **Follow main window** enabled, the panel scales to fit the available
screen width and up to 90% of its height. The JV-880, SC-880, JV-1080,
JV-2080 and XV-3080 prefer a width of at least 930 pixels for readability.
The JV-1080, JV-2080 and XV-3080 can shrink to 620 pixels to fit above
or below the VM without covering it.
If the panel fits neither below nor above the VM, 86Box tries to place it
beside the VM. The windows can still overlap if no side has enough space.
On Wayland, the compositor controls placement.

Closing the panel keeps the
synth running. Reopen it with **Tools → Sound → Show MIDI synthesizer panel**.

## Additional interactive panels

Build the [88emu plugin](roland-sc55mkii.md#building-the-plugin-on-linux)
including `88emu-modules.diff`. Use **Tools → Sound → Show MIDI synthesizer panel**.
For models absent from scan results, use the manual options in the ROM manager.

- **SC-55, SC-88VL, SC-155 and SC-155mkII** use the SC-55 shortcuts.
  The VL adds SC-55 MAP and EQ. The SC-155 models have nine faders.
  The faders start on LEVEL. Press B for PAN and V to return to LEVEL.
  Pressing the active mode again disables the faders. Press it once more
  to re-enable them. The panel has no fader mode indicator.
- **CM-32L, CM-32LN, CM-32P and CM-64** have volume and a MIDI lamp.
  Right-click and choose **LCD only** for the service display. CM-64 shows PCM above LA.
  CM-32L and CM-32LN also support this panel with Munt.
  **SC-55ST** shows incoming MIDI activity and volume without an LCD.
- **JV-1080 and JV-2080** start in GM mode. Left and Right change parts.
  Up and Down turn VALUE. P, A and R select Perform, Patch and Rhythm.
  Use = or keypad + for INC and - for DEC. Shift accelerates changes.
  Hold Shift and press P to return to GM mode. The JV-1080 has 34 mapped
  switches and the JV-2080 has 38. On the JV-1080, press **PARAMETER**
  to choose an edit group with the eight buttons below the display.
  Read the top row for Patch or Rhythm, the middle row for Performance
  or GM, and the bottom row for System. For example, the seventh button
  selects TVF in Patch mode and PAN in Performance mode. Hover over a
  button to see its assignments. See the [JV-1080 owner's manual, page 33](https://static.roland.com/assets/media/pdf/JV-1080_OM.pdf#page=33).
- **SK-88Pro, SC-880, PRO-E, MV-30 and XV-3080** have experimental layouts.
  The SK uses its own switch matrix. The SC-880 includes the digit strip.
  The PRO-E exposes 35 arranger and setup switches. The MV-30 has eight
  track faders. The XV-3080 has 41 mapped switches and VALUE. Rebuild
  88emu with the current patch to use the eight switches from COM to TVA.
  The SK-88Pro and PRO-E keyboards and benders are display only.
  These five layouts still need validation against running firmware.

### Panel fixes and verification

Update both 86Box and the [88emu plugin](roland-sc55mkii.md#building-the-plugin-on-linux)
for the SC-155 switches, JV-1080 display and XV-3080 editing buttons.
Older plugins scan only the first 40 XV-3080 switch positions. The XV-3080 uses
positions 47 through 40 for its bottom editing row, from left to right.

| Panel | How to check it |
| --- | --- |
| SC-88Pro | Check that the EFX strip is visible below the edit buttons at both full and reduced window sizes. |
| SC-8820 and SC-8850 | Press the center of VOLUME for PREVIEW. On the SC-8850, press the separate VALUE dial to activate PUSH. |
| SC-155 and SC-155mkII | Press **2**, then **8**. The display should show parts 02 and 08 in turn. Press **PART SEL** (C), then **2** to select part 10. The original SC-155 scans buttons 1–8 on bit 7 and the MkII uses bit 3. |
| JV-880 | With a sustained note, turn VOLUME to zero and back to 100. The sound should mute and return without changing DATA. |
| JV-1080 | In GM mode, press **SYSTEM** (M), then Right and Left. The underline moves between fields even when the text stays the same. |
| JV-1080, JV-2080 and SC-880 | Use `=` or keypad `+` for a single increment. On the JV panels, Shift also operates the hardware SHIFT switch. Releasing Shift before `+` now releases INC correctly when you let go of the key. |
| XV-3080 | Check the eight buttons between UTILITY and EXIT in order. They are COM, FX, CTRL, WAVE, LFO, PITCH, TVF and TVA. |
| PRO-E | MIDI FUNC and PARAMETER each have a menu lamp. REVERB appears once with its own lamp. |
| Keyboard focus | Tab to a button and press Space to activate it. With focus on a dial, Space retains the model’s shortcut, such as PREVIEW on the SC-880. On panels with two dials, focus VOLUME and press Down to lower the volume by one without turning VALUE. Left and Right still operate the panel shortcuts while VOLUME has focus. |
| MV-30 | Move a track fader and restart the same model. The panel follows the reset value of 1023. |
| LCD only | Check the dot matrix and the SC-880 digit strip. The SC-8850 now uses the same compact display sizing logic as the other graphic panels. |

Qt fits wide captions to their available space and separates the SC-8850
title from the ALL label. It draws each panel family separately. The SC-155 and MV-30 faders and
their scale markings share the same layout coordinates. Full-size CM
panels update the MIDI lamp without drawing the hidden service display.
Selecting **LCD only** resumes service display rendering.

The 88emu and Sound Canvas render threads count pending audio blocks so
multiple polls can share a wakeup. Fast-forward queues at most one additional
block while the renderer is busy, so playback can resume without a backlog.
Automation steps retain every request. Shutdown stops rendering without requesting
an extra block. If Sound Canvas activation fails, 86Box releases the plugin
and log before opening a panel. The 88emu plugin reuses display buffers and
copies only the character data and LEDs needed by the SC-55 display interface.

**December 23, 2026 Linux verification** covered 64 Qt tests, 44 SCC-1 suite tests and 15
offscreen VM runs. The VM runs covered 11 models through 88emu, CM-32L and
CM-32LN through Munt, and SC-55 and SC-55mkII through Nuked. A simulated
activation failure also confirmed plugin and log cleanup.

**December 24, 2026 front-panel verification** covered the default Qt
offscreen desktop and simulated 1920 × 1080 and 1920 × 1040 desktops. On each,
all 72 tests passed with the MC-80 flash installed. The 44 SCC-1 suite
tests passed, including the JV-880 output level check. All four firmware
tests below passed with the rebuilt plugin.

Qt tests check all eight XV-3080 editing buttons. A compile-time check
in the patched plugin verifies their press and release events. Reducing
the scan to 40 positions makes the build fail as expected. Firmware ROMs were
unavailable for end-to-end checks of the XV-3080, SK-88Pro, SC-880,
PRO-E and MV-30.

To repeat the four panel firmware tests, use a Linux build with
`BUILD_TESTING=ON`. Set `build` to the 86Box build directory and adjust the
plugin and ROM paths below. Include the SC-55 directory for shared wave ROMs.

```sh
build=build
export EMU88_MODULE_PLUGIN=/path/to/88emuClapHeadless.clap
export EMU88_ROM_PATH=/roms/sc155:/roms/sc55:/roms/sc155mk2:/roms/nu10b:/roms/sc8850
cmake --build "$build" --target mt32_88emu_tests
ctest --test-dir "$build" -R '^Roland\.Firmware\.' --output-on-failure
```

The tests check part selection on both SC-155 revisions, cursor movement
on the JV-1080 and PART and VALUE changes on the SC-8850.
CTest skips them when `EMU88_MODULE_PLUGIN` is unset.

## Sound Canvas CLAP

The separate Nuked SC-55 plugin needs this patch for SC-55 and SC-55mkII
controls. Older versions with the LCD extension retain their read-only display.
On Linux with SpeexDSP development files installed, start in the 86Box checkout.

```sh
box=$PWD
git clone https://github.com/johnnovak/Nuked-SC55-CLAP.git ../Nuked-SC55-CLAP
cd ../Nuked-SC55-CLAP
git checkout 9c9920e3830d5ec9bf7b9858804264fa8212c009
git apply "$box/tools/nuked-sc55-panel.diff"
cp "$box/src/sound/clap/emu88_sc55.h" include/
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Place `build/Nuked-SC55.clap` in `roms/plugins/` beside 86Box.
Set `SOUNDCANVAS_ROM_PATH` to the parent of the plugin's versioned ROM folders.
