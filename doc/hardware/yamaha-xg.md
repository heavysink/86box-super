# Yamaha DB50XG, DB60XG and MU50

The DB50XG and DB60XG are wavetable daughterboards for the Wave Blaster header
of a sound card. 86Box runs each board's own firmware on an emulated H8/3002
processor and SWP00 sound chip, both taken from MAME 0.289, so the voices, the
effects and the XG commands are the board's own.

In **Settings → Sound → MIDI**, choose **Yamaha** as the MIDI output device
and click **Configure**. The dialog is the one the Roland outputs use. It
looks for both boards' ROM files below the **ROM location** and lists the
boards under **Wavetable daughterboard**; choose one and click **OK**. The
board plays what the guest sends to its MIDI port: the MPU-401 of a Sound
Blaster 16 or of another card, or the standalone MPU-401.

While the machine runs, **Tools → Sound → MIDI output device → Yamaha**
switches between the two boards.

- The boards have no display, no buttons and no saved settings.
- The sound passes through the sound card's MIDI volume and filters where the
  card has them, as a daughterboard's output passes through its card's mixer.
- Only MIDI in and sound out are emulated. MAME's drivers have nothing else
  for these boards.

The build option is `YAMAHA`, on by default.

## MU50

The MU50 is the tone generator the DB50XG was made from: the same sound chip
and wave ROMs, an H8/3003 processor, a front panel and battery-backed memory.
86Box runs its firmware the same way as the boards'. **This part is not
finished.** What is there:

- **Sound.** It is a MIDI output like the boards. In **Configure** it is
  under **Synthesizer / sound module**, which is where the dialog now opens.
- **Four firmware versions**, each a program ROM of its own name. One folder
  may hold several. **Firmware** in the dialog lists the versions the scan
  found; the chosen one is saved as `rom_revision` in `[Yamaha MU50]`. With
  no version saved, the newest one in the folder is used: that is what
  **Manual / default** means, for a folder given by hand and for the default
  folder `sound/yamaha/mu50/` alike.
- **The unit runs the version that was chosen, or does not start.** A program
  ROM passes only as the version whose file name it has, so another
  version's program under the chosen name is refused, and so is a version
  name the MU50 does not have. In the dialog a saved version whose files
  have gone stays on show as unavailable until another is chosen, with the
  advice to scan again. For a version name the MU50 does not have, the
  advice is to choose a version that is there or **Manual / default**.
- **Start-up.** The unit needs 7.5 s of its own time before it plays. 86Box
  runs those 8 s when the device opens, which takes about 0.3 s.

What is missing:

- **The front panel.** Its display and buttons are emulated inside (the
  firmware needs the LCD controller to answer) but 86Box does not show them.
- **The battery.** The 64K of memory the battery keeps is empty at every
  start, so the unit starts from its factory settings each time.
- **The two A/D inputs** and the host connector for a serial cable. The host
  switch is fixed at MIDI.

| Program ROM | Version | SHA-256 |
| --- | --- | --- |
| `Yamaha MU50 (1.06) [27C4096].bin` | v1.06, 96-Apr-19 | `29fe50715aa6fb2c7ffa2c1e687cf1476b7cbd299fc734a4f719250f28684174` |
| `xr174c0.ic7` | v1.05, 95-Aug-21 | `0e47e63077868960f487d2711df785acc0ae4ce4970568911b279344a0cee6b5` |
| `yamaha_mu50.bin` | v1.04, 95-May-22 | `a22453f48b8f5b9dd0d988029e1c724a87d5ba425aeecd604de6dc7994804175` |
| `xq332e0.bin` | v1.02, 95-Apr-20 | `f41e001c37487e0ea434459c5bdf70b3068298c37eb6569d547114879e24d326` |

Each is 524,288 bytes. The two wave ROMs are `xq057c0.ic18` and
`xq058c0.ic19`: the same data as the boards' `xq730b0.ic9` and
`xq731b0.ic10`, under the MU50's names. v1.05, v1.04 and v1.02 are the three
of MAME 0.289's ROM set. v1.06 is not in MAME's list, and its file name here
is that of the one dump I know of; the version and date are the ones the
firmware shows.

All four versions were compared with MAME 0.289, from empty battery memory:
the 20 s test song on each, and the four note patterns on v1.06, give the
same samples as MAME with the fixes off. (For v1.06 MAME ran the program
under v1.05's file name.) Without the fixes the MU50 leaves notes sounding
in every pattern, on every version. With them all end in silence. Only the
first fix does anything in these runs; the second changes no sample.

## ROM installation

Each board needs the three files of its MAME ROM set. The two wave ROMs are
the same on both boards.

| File | Board | Size | SHA-256 |
| --- | --- | ---: | --- |
| `xr253a0.ic7` | DB50XG program | 524,288 bytes | `a0eec6fe782f8b2e8e4278f1f6b1ea81ec67dcde6018df732cb6f0e238804c61` |
| `xr560b0.ic7` | DB60XG program | 524,288 bytes | `b42a83282b26f80e85fb5141bc4d9bfbf51544a1a2361c1c62bbdb27034e9e59` |
| `xq730b0.ic9` | both, wave ROM 1 | 2,097,152 bytes | `6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c` |
| `xq731b0.ic10` | both, wave ROM 2 | 2,097,152 bytes | `d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558` |

Put them in `sound/yamaha/db50xg/` or `sound/yamaha/db60xg/` under one of the
usual 86Box ROM roots, or keep them anywhere and let **Configure** find them:

- **Scan** checks every file below the ROM location by size and SHA-256. A
  board is found where one folder holds its three files under the names
  above. One folder with all four files serves both boards. The scan does not
  open ZIP files, so extract them first. It reads only files of the boards'
  two sizes and does not look for Roland sets. While it runs, **OK** is not
  available.
- With a found board chosen, **OK** here and then **OK** in Settings save its
  folder as `rom_path` in `[Yamaha DB50XG]` or `[Yamaha DB60XG]` for that
  machine, and then only that folder is searched. **OK** here also saves the
  ROM location, once for all machines, as `yamaha_rom_root` in the global
  configuration file.
- A board that was not found is offered with the firmware **Manual /
  default**: give its folder yourself, or leave the folder empty to use the
  ROM roots. Once a board has been found, the others like this show only
  with **Show manual, unavailable and sound-only options**.
- **OK** checks the three files of the found board once more. If one has
  gone or changed since the scan, it says so and asks for a new scan. If that
  scan does not find the set in the same folder again, nothing is chosen for
  you: choose the board where the scan found it, or ask for **Manual /
  default** yourself. A folder given by hand is not checked: the board
  checks it when it starts.
- **Cancel** here changes nothing. **Cancel** in Settings afterwards drops
  the board that was chosen, but keeps the ROM location that **OK** here
  saved.

The board starts only if all three files have the right size and SHA-256.
Otherwise a message names the first file that is missing or wrong. Both
boards' files have the same sizes, so only the checksum can refuse a DB60XG
program under the DB50XG's name. After putting the files right, use
**Tools → Sound → MIDI output device → Restart device**.

Use the program ROM as it was dumped. Each of its 16-bit words has its two
bytes swapped, and the loader swaps them back. ROM images are not distributed
with the code.

## Behaviour

- **Start-up.** A real board needs 1.0 s (DB50XG) or 1.5 s (DB60XG) to set
  up its sound chip. 86Box runs that part at once when the device opens, in
  about 0.1 s, and discards its sound.
- **MIDI timing.** A byte goes to the board when the guest's MIDI port has
  finished sending it, at that moment within the 10 ms sound block. The
  firmware has it about a third of a millisecond later, which is the time its
  ten bits take on the board's serial input. This delay does not grow.
- **Commands from 86Box.** The MIDI menu's resets and **All notes off** wait
  for the guest's current message to end. They never land inside a SysEx or
  between a status byte and its data. If the guest then goes on without
  repeating its status byte, 86Box sends that byte again first.
- **A reset of the guest's MIDI port** ends that wait. A program that resets
  the MPU-401 in the middle of a message never sends the rest, so 86Box's
  commands go out at the moment of the reset. The board drops the part it has
  at the next status byte, as it would on a cable.
- **A full queue.** Up to 1,024 bytes can wait for the board's serial input.
  Software that writes faster than MIDI speed for long enough loses messages,
  and the log says so once. A note, a controller or any other message of
  fixed length is taken only if all of it fits, so the board never gets part
  of one. A SysEx has no fixed length and can lose data. It is taken only
  with room for its end mark, and that room is kept until the guest ends it.
  So the board gets the end of every SysEx it has begun. The firmware takes
  each parameter of a SysEx when its value arrives, so the part before the
  loss has taken effect.
- **A change of device while the machine runs.** A board that is chosen or
  restarted in the middle of a 10 ms sound block starts in step with the
  guest: its first block is silent up to the moment it opened.
- **A failure of the emulation** stops the board, not 86Box. The board goes
  silent, a message gives the reason, and **Restart device** starts it again.
- **Cost.** About 0.4 ms of host time per 10 ms of sound over the test song,
  and 0.8 ms in its busiest passage with all 16 channels playing (i7-12700K,
  measured outside 86Box). The board runs on the emulation thread.

## Notes that never faded or never ended

In MAME 0.289, notes on these boards can hold their level when they should
fade, and can play on after the key is released. There are two causes. Both
are fixed in `mame/sound/swp00.cpp`, and each SWP00 has its own switch for the
fixes (`set_hang_fixes`), which only these two boards turn on.

1. **A new target after the decay is done.** The chip's envelope has one decay
   stage. The firmware makes the later ones itself: when a voice has reached
   its target, it writes a new decay speed and a quieter target. MAME's chip
   model ignored a target that arrived after the decay was marked as done.
   The fix starts the decay again when a quieter target arrives. It leaves a
   target that is not quieter alone, because that one belongs to the voice's
   next note and the firmware frees a voice that reads as decaying and
   silent. Three things went wrong without the fix:
   - **Pianos, guitars, basses and mallets never faded** while the key was
     held. Five seconds on, a held piano chord is now at a sixtieth of its
     level, where it used to be at half. Sounds that sustain, such as strings,
     are unchanged.
   - **Drums rang on for good** when their note-off came after the voice had
     reached its target. Of the 61 drums of the standard kit, struck and
     released one after another, 27 left their voice running, and the board
     was never silent again. Roland's SCC-1 demo song left nine voices
     sounding when it ended.
   - **Any release could fail.** A release is two writes 1.3 µs apart, the
     decay speed and then the target. If the model computes a sample between
     them, the decay finishes against the old target first.
2. **A voice freed during its attack.** Every tick the firmware frees a voice
   whose status reads an attenuation of `38` or more. An attack from silence
   reads that high for its first 16 samples (0.36 ms), and the firmware's
   first poll can come 0.34 ms after the note-on. The chip keeps playing a
   freed voice, and its note-off never comes. The fix reports an attacking
   voice as `37` at most. The threshold is from the DB50XG firmware's own code.

The second cause is probably a timing error of MAME's H8 core, not of the
chip. The core charges two clock states for every memory access, while the
firmware sets the bus controller so that RAM words take four and sound chip
registers six. With those lengths the first poll comes later than 0.36 ms and
the first fix alone is enough. That change is not made here: its output could
no longer be compared with MAME's, and nobody has measured a real board.

## Implementation

`src/sound/midi_yamaha.cpp` is the 86Box device. `src/sound/yamaha/` is the
synthesizer core, and its `README.86Box` lists what comes from MAME and every
local change.

- **MAME's files run unchanged**, apart from the marked fixes, on a small
  stand-in for MAME's own core (`compat/`). Where timing depends on it, the
  stand-in does what MAME does, which is why the output can match MAME's
  sample for sample.
- **The device sees the core through `yamaha_xg.h` only.** The core's other
  headers reuse MAME's names, such as `device_t`, and stay private to it.
- **The ROM check shares its SHA-256 code** with the Roland devices. It is
  built once as `rom_sha256` whenever `SCC1` or `YAMAHA` is on.
- **The H8 opcode tables are checked in** (`generated/`), so the build needs
  no Python. A test makes them again and compares.

To move to a newer MAME, copy the same files over `mame/`, make the marked
changes again, make the opcode tables again, and run the tests with ROMs. If
MAME's own output changed, the fingerprints in
`tests/sound/yamaha/board_test.cpp` have to be made again from recordings of
that MAME (`mame wavesynth -waveblaster db50xg -min <file> -samplerate 44100
-wavwrite <out>`; MAME starts a MIDI file 10 s after power-on, and so do
these tests).

## Tests

`ctest -R '^Yamaha\.'` runs them. Those that need the ROMs are skipped unless
`YAMAHA_ROM_DIR` names a folder that holds `db50xg/` and `db60xg/`.

| Tests | ROMs | What they check |
| --- | --- | --- |
| `Swp00.*` | no | Each fix with it off, where the fault shows, and on: a release at every position within a sample, a quieter target after the decay, the next note's target left alone, an attack that never reads as dead. Two chips side by side keep their own setting |
| `MidiSerial.*`, `Core.*` | no | The MIDI transmitter's bit times, and the stand-in core's timers and memory map |
| `Device.*` | no | The 86Box device on a stand-in for the synthesizer: rendering up to each byte's time, host commands between messages, real-time bytes, a full queue, a port reset in the middle of a message, missing or wrong ROMs, a failed core, a restart, a restart 0, 5 and 9 ms into a sound block, the sound card's volume, the list of ROM files given to the settings |
| `H8TablesMatchTheirGenerator` | no | The checked-in opcode tables are what MAME's generator makes |
| `Runs/Board.WithoutFixes*` | yes | With the fixes off, ten runs give the same samples as MAME 0.289: a 20 s song and four note patterns on each board |
| `Runs/Board.WithFixes*`, `TwoBoards.*` | yes | With the fixes on, every note of the patterns sounds and ends, the output is the reviewed one, and two boards with different settings do not affect each other |
| `Synth.*` | yes | The core's interface: a live note, a held piano note that fades, all 61 drums of the standard kit ending, 3,000 bytes in a row each read by the firmware 320 to 360 µs after it was sent, any block size, wrong ROMs, a bounded queue, a contained fault |
| `RolandConfig.Yamaha*`, `RolandConfig.OkWaits*`, `RolandConfig.AFoundSet*`, `RolandConfig.AfterARefusedSet*`, `RolandConfig.ARepaired*`, `RolandRoms.FindsBoards*` | no | The settings, in `sc55_panel_tests` (`ctest -R '^Sc55Panel$'`): the dialog opens on the daughterboards, lists both boards, counts only Yamaha sets in a folder that also has Roland ones, keeps a saved board, takes a folder typed by hand, and once one board was found offers the other only with the manual options. **OK** is refused while a scan runs, at the first scan and at a later one, also after the choices are changed meanwhile. A found board whose program ROM has gone or become the other board's since the scan is refused, also with the other board whole in the same folder, and a folder given by hand is still taken. After such a refusal a scan that finds the set only in a subfolder, or not at all, leaves the model unchosen and **OK** off, also when the choices are shown again; the old folder does not come back as a manual one and no other board is chosen. The set can then be chosen where it was found, or the old folder by asking for the manual option. A set put back in place is chosen again by the scan, and a whole set that is only outside a new scan folder stays chosen as the saved folder. With `ROLAND_ROM_DIR` set, `RolandConfig.YamahaScanLeavesRolandImagesAlone` checks that a Yamaha scan of a folder with Munt and 88emu images reports the two boards only. The scan finds two boards that share their wave ROMs, in a folder each or in one folder, and not a board whose program ROM is the other board's |
| `Runs/Board.*/mu50_*`, `Synth.*`, `DeviceRom.TheMu50*` | yes, in `mu50/` | The MU50: eight runs against MAME 0.289 (five on v1.06, the song on the other three versions) with the fixes off, the same runs ending in silence with them on, a live note after the 8 s start-up, a board's program and another version's program refused, a guest note on each firmware through the device, and another version's program under the chosen file name refused by the device. Each of these asks only for the files it needs, the two wave ROMs included, so a library with MAME's three versions runs all but the v1.06 runs and one without a wave ROM skips the MU50. `Device.TheMu50*` and `RolandConfig.YamahaModule*` need no ROMs: which firmware the device loads (the one the settings name, else the newest there, no other in place of a named one that is missing, and none for a name the model does not have), and the dialog listing the versions found and saving the choice. `RolandConfig.ManualDefault*` and `RolandConfig.ASavedFirmware*`: **Manual / default** saves no version even after another was looked at, a saved version whose program ROM has gone is shown as unavailable and cannot be accepted, a saved version name the model does not have gets the advice to choose and keeps it after a scan and after Enter, and a saved version outside the scan folder stays chosen and is still checked at **OK** |
| `DeviceRom.*` | yes | The device on the real core: a guest note on both boards, a SysEx that changes the sound, All notes off from 86Box, also after a port reset inside a SysEx, a restart in the middle of a message, the other board's program refused |

## Checked in the running program

On 2026-12-24 both boards were run in 86Box itself, in a build with the
automation interface (`-DAUTOMATION=ON`) and no window: a 486DX2-50 with a
standalone MPU-401 at 330h, with the MIDI device's own sound recorded. The
script that drives these runs is kept outside the repository.

| Run | What the guest did | Result on both boards |
| --- | --- | --- |
| Port writes | A note, an XG master volume SysEx and the note again, a hard reset in the middle of a SysEx with a note held, the note again | Silent before the first note. The SysEx makes the note 16 times quieter. Silent after the reset, and the note after it is as loud as the first. Silent at the end |
| MS-DOS 6.22 | Roland's MPUPLAY plays the 20 s test song and then Roland's 143 s demo song for the SCC-1, "Martians in Love" | 186.7 s recorded for 186.7 s emulated. The loud and quiet parts of the test song fall where they do when the core plays it alone (correlation 0.997 and 0.995). No clipping, no lost bytes, and silence 8 s after the second song |
| DOOM II 1.9 | The game's own General MIDI driver (DMX, port 330h) plays the title music, the level music of the first demo and, after **New Game**, the music of level 1. The music volume is then turned down to nothing and back up, and the game is left with **Quit** | All three songs play. With the volume at nothing the output is all zeros, which a voice left behind by one of the songs would not be. The music comes back with the volume. After Quit the sound dies away and is all zeros from 4 s on. No lost bytes and no clipping |

The second run is where the drums that rang on were found. The test song and
the note patterns had not shown them. The third run is one game with one
sound driver; other games' drivers were not tried.

The MU50 was run the same way on 2026-12-24, on firmware v1.06: the port
writes (first note 1,132, the SysEx makes it 16 times quieter, silent after
the hard reset and at the end) and MS-DOS with MPUPLAY (186.7 s recorded for
186.7 s emulated, no lost bytes, silent after the demo that left drums
ringing on the boards before the first fix was widened; loudness correlation
with the core alone 0.994). DOOM II was not run on it. In the settings, on
the hidden display, a scan of a folder with all four program ROMs listed
the MU50 with four firmware versions; v1.05 was chosen and saved, and the
machine went on with it without a message. **Manual / default** then saved an
empty `rom_revision`. With `rom_revision = v1.03` written into the file by
hand, the start gave the message that this model has no such firmware; the
dialog then showed v1.03 as unavailable with **OK** off and the advice to
choose a version, also after **Scan**, and v1.06 could be chosen and saved
in its place.

The settings were operated the same day in a normal build with its window on
a display that is not shown (gamescope's headless mode), with mouse and
keyboard input and a copy of both boards' ROM files:

| Step | Result |
| --- | --- |
| The MIDI output list | One **Yamaha** entry next to **Roland**. The two boards are no longer entries of their own |
| **OK** with no board chosen | The message *Click Configure to choose a Yamaha model or select another MIDI output* |
| **Configure**, a folder name with a mistake in it, **Scan** | *Choose a readable folder using an absolute path* |
| The right folder, **Scan** | *Found 2 ROM set(s)*. Both boards are listed, each with its own folder |
| **Cancel** | The machine's file and the global file are the same, byte for byte |
| The DB60XG, **OK**, **OK** | `midi_device = db60xg`, its `rom_path`, and `yamaha_rom_root` are saved. The machine starts with the board and no message |
| The MIDI menu | A **Yamaha** submenu with both boards and the current one marked |
| A switch to the DB50XG, which had no files | The message that names the three files and the folder to put them in |
| **Restart device** with the files in the default folder, moved away, and back | No message, the message, no message |
| **Settings** again, **Configure** | The Yamaha entry is selected and shows the board. The dialog opens on the saved ROM location, already scanned, with the board still chosen |
| **Configure** for Roland | Opens on its sound modules as before |
| A found board, its program ROM moved away after the scan, **OK** | Refused with *These ROMs have changed or are missing. Scan again* |
| The file put back, **Scan**, **OK**, **OK** | The board's own folder is saved as its `rom_path` |
| The saved board's three files moved into a subfolder, **OK**, **Scan** | Refused, then *The previous selection is unavailable. Choose a model or cancel to keep your settings*, no model chosen and **OK** off. With the board chosen again, its new folder is shown and **OK** is on |
| Another ROM location, **Scan**, the DB60XG, **OK**, then **Cancel** in Settings | The machine's file is the same, byte for byte. The new ROM location is in the global file |

No sound was recorded in these runs, and the summary in the VM manager was
not looked at. A scan of a local folder is over too soon to see **OK**
unavailable in the window; the tests hold the scan open for that.

## Limits

- The boards were compared with MAME, not with real hardware. The first fix
  goes by what the firmware writes to the chip. How fast a real board's piano
  fades was not measured.
- The effects and all other sound generation are MAME's SWP00 model, with the
  two fixes above.
- The MU50 has no panel and no battery yet; see its section above.
- One CPU per machine and 16-bit big-endian buses only in `compat/`. The
  MU90 and MU100 would need more: their sound chip is a processor of its own.
- No save states.
- The settings dialog also lists the device types **Synthesizer / sound
  module** and **MIDI card**, which have no Yamaha models. For a found board
  its **Firmware** box says **Auto-detect**: each board has one firmware.

## Licences

MAME's files and the stand-in core are under the BSD-3-Clause licence in
`src/sound/yamaha/LICENSE`; each of MAME's files names its authors. That
licence allows their use in 86Box as long as the notices stay. The ROMs
belong to Yamaha and are not part of 86Box.
