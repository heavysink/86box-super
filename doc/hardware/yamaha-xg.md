# Yamaha DB50XG and DB60XG

The DB50XG and DB60XG are wavetable daughterboards for the Wave Blaster header
of a sound card. 86Box runs each board's own firmware on an emulated H8/3002
processor and SWP00 sound chip, both taken from MAME 0.289, so the voices, the
effects and the XG commands are the board's own.

In **Settings → Sound**, choose **Yamaha DB50XG** or **Yamaha DB60XG** as the
MIDI output device, then **Configure** to choose the ROM folder. The board
plays what the guest sends to its MIDI port: the MPU-401 of a Sound Blaster 16
or of another card, or the standalone MPU-401.

- The boards have no display, no buttons and no saved settings.
- The sound passes through the sound card's MIDI volume and filters where the
  card has them, as a daughterboard's output passes through its card's mixer.
- Only MIDI in and sound out are emulated. MAME's drivers have nothing else
  for these boards.

The build option is `YAMAHA`, on by default.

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
usual 86Box ROM roots. To use another folder, choose it with **Configure**.
This saves `rom_path` in `[Yamaha DB50XG]` or `[Yamaha DB60XG]` for that
machine, and then only that folder is searched.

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
| `Device.*` | no | The 86Box device on a stand-in for the synthesizer: rendering up to each byte's time, host commands between messages, real-time bytes, a full queue, a port reset in the middle of a message, missing or wrong ROMs, a failed core, a restart, a restart 0, 5 and 9 ms into a sound block, the sound card's volume |
| `H8TablesMatchTheirGenerator` | no | The checked-in opcode tables are what MAME's generator makes |
| `Runs/Board.WithoutFixes*` | yes | With the fixes off, ten runs give the same samples as MAME 0.289: a 20 s song and four note patterns on each board |
| `Runs/Board.WithFixes*`, `TwoBoards.*` | yes | With the fixes on, every note of the patterns sounds and ends, the output is the reviewed one, and two boards with different settings do not affect each other |
| `Synth.*` | yes | The core's interface: a live note, a held piano note that fades, all 61 drums of the standard kit ending, 3,000 bytes in a row each read by the firmware 320 to 360 µs after it was sent, any block size, wrong ROMs, a bounded queue, a contained fault |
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

## Limits

- The boards were compared with MAME, not with real hardware. The first fix
  goes by what the firmware writes to the chip. How fast a real board's piano
  fades was not measured.
- The effects and all other sound generation are MAME's SWP00 model, with the
  two fixes above.
- One CPU per machine and 16-bit big-endian buses only in `compat/`. The
  MU90 and MU100 would need more: their sound chip is a processor of its own.
- No save states.

## Licences

MAME's files and the stand-in core are under the BSD-3-Clause licence in
`src/sound/yamaha/LICENSE`; each of MAME's files names its authors. That
licence allows their use in 86Box as long as the notices stay. The ROMs
belong to Yamaha and are not part of 86Box.
