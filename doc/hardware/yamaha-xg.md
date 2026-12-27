# Yamaha MIDI sound modules and wavetable daughterboards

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

## Front panels

With an MU50, MU90, MU100 or MU100R selected, open **Tools → Sound →
Show MIDI synthesizer panel**. Right-click the background for **LCD only**.
The buttons drive the firmware. Its display memory and lamps update the
window, including part selection, meter activity and editing menus.
Hover over a button to see its shortcut. Right-click a button to keep it
pressed while you click another one. A cyan outline marks each held
button. Right-click it again to release it, or press **Esc** to clear
all holds. Opening the panel menu, hiding the panel or switching to
another window also clears them.

For example, on the MU15, right-click **PLAY/EDIT**, left-click **VOL**,
then release **PLAY/EDIT** before changing the value. The MU5 **OCT HOLD**
and MU15 **EDIT HOLD** buttons still toggle with a left-click. The firmware
controls how quickly a held button repeats.

- Use **[** and **]** for PART, the left and right arrows for SELECT,
  and **−** and **+** for VALUE. The MU100R wheel sends up to five VALUE
  steps per second. Up to 32 steps can wait in the queue, so the value
  may keep changing after you stop turning. Faster turns can lose steps.
- **P**, **E**, **U**, **F** and **M** select PLAY, EDIT, UTIL, EFFECT
  and MODE. **Q** selects EQ on models that have it. Use **S** for
  MUTE/SOLO, Return for ENTER and Backspace for EXIT.

The volume knob adjusts output gain in 86Box. It keeps its setting across
device restarts and shares it with Sound Canvas gain knobs. The power switch and A/D
inputs are decorative. The LCD uses an approximate character font and
segment layout. The LCD omits the MIC, LINE and BANK/PGM# legends.
Neither daughterboard has a panel.

## FB-01, TG100, MU15, MU90B and MU100B

Choose **Yamaha → Configure → Synthesizer / sound module**. Scan the
directory containing the extracted ROMs. The default folders are under
`roms/sound/yamaha/`. The emulator checks file sizes and SHA-256 hashes.
Supply your own ROMs, including the shared SWP30 sine table for both B models.
For the FB-01, rename MAME’s `nec__-011_xb712c0__8709ex700__d27c256c-15.ic11` to `Yamaha_FB01.bin`.

| Folder | Required files |
| --- | --- |
| `fb01/` | `Yamaha_FB01.bin` |
| `tg100/` | `xk731c0.ic4`, `xk992a0.ic6` |
| `mu15/` | `xv684c0.bin` (combined program and waves) |
| `mu90b/` | `xt040c0.ic9`, `xs518a0.ic22`, `xs743a0.ic23`, `sin-table.bin` |
| `mu100b/` | `xu50710.ic11`, `sx518b0.ic34`, `sx743b0.ic35`, `xt445a0-828.ic36`, `xt461a0-829.ic37`, `xt462a0.ic39`, `xt463a0.ic38`, `sin-table.bin` |

Open **Tools → Sound → Show MIDI synthesizer panel**. Try the following
controls to check the firmware response. The drawings and fonts are approximate.

- **FB-01** runs a Z80 and YM2164 FM synthesizer. Start on MIDI channel 1.
  This module predates General MIDI. SYSTEM opens the configuration menu.
  Use the eight switches to select instruments, voices and settings.
  The dial next to the display controls output gain in 86Box.
- **TG100** runs an H8/520 and MultiPCM. EDIT switches from the voice name
  to part parameters. PLAY returns to the main screen. Hold **T** and **E**
  together (PART and EDIT) for the system pages. The YM3413 effects,
  indicator lamps and EEPROM writes are missing.
- **MU15** runs the SWX00 from a shared program and sample ROM. VALUE +
  changes GrandPno to BritePno. The 25 black and white keys play notes by
  default. Hold **P** while clicking a key to use its printed function, or
  click **EDIT HOLD** before selecting the function and again before changing
  its value. Hold **X** (XG BANK) while clicking VALUE to change the bank.
  86Box places **EDIT HOLD** and the output volume dial below the display.
  Audio is dry stereo, so editing effects has no audible effect.
- **MU90B and MU100B** run their own firmware with the SWP30. The panels
  show power and MIDI A/B lamps. MIDI A flashes for the single emulated
  input. MIDI B stays dark. Neither module has an LCD.

On the TG100, MU90B and MU100B the analog input controls, sockets and
power switches are shown for reference. The output volume dial works.

These modules start from defaults each time. The volume control sets host
gain independently of the firmware. No module settings are saved to disk.

## MU5 and MU10

Select **Yamaha → Configure → Synthesizer / sound module** and scan the
folder containing the extracted files. For the default location, use
these folders under `roms/sound/yamaha/`. Each pair is checked by SHA-256.

| Folder | Program | Wave data |
| --- | --- | --- |
| `mu5/` | `yamaha_mu5_program_xq201a0.bin` | `yamaha_mu5_waverom_xp50280-801.bin` |
| `mu10/` | `xs289a0.ic07` | `xr709a0.ic11` |

Open **Tools → Sound → Show MIDI synthesizer panel** for either module.
Both show the right side next to the top panel. Drag **VOLUME** below
**LINE OUT/PHONES** up to raise the overall output level or down to lower it.

- **MU5** runs its General MIDI firmware on an H8/3002 with a YMW-258-F
  (MultiPCM). The panel shows the eight-character name, part, signed value,
  pan, octave and level meters from LCD memory. Use brackets for PART, minus and plus for
  VALUE, Up and Down for octave, M for mute and Backspace for exit.
  The 25 keys marked with digits and functions play notes by default.
  Hold both Up and Down or click **OCT HOLD** before using a printed
  function such as VOL or entering digits and pressing Return. Click
  **OCT HOLD** again to play notes. **VOL** adjusts the selected part.
  Leaving the panel releases both octave keys.
  The layout is approximate. The display uses the existing character controller in
  place of the LC7985.
- **MU10** uses the H8/3002 and SWP00 with a single wave ROM. Like the
  hardware, it has no LCD. The red POWER light briefly goes dark when
  a note arrives. The two **A/D INPUT VOLUME** controls on top are
  shown for reference only.
- Start with the volume low when switching to the MU5. In tests it played
  about 10 dB louder than the other modules. Loud passages can clip inside
  the emulated chip before output gain is applied. The output level
  has not been calibrated against a physical MU5.
- Analog inputs, MIDI output from the modules and persistent battery RAM
  are unsupported.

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

## MU90

The MU90 is the next tone generator in the line: 64 voices, more effects, and
the SWP30 sound chip, which is a processor of its own that runs the effects.
Its CPU is the boards' H8/3002. **This part is not finished either.** What is
there:

- **Sound**, as a MIDI output, under **Synthesizer / sound module** in
  **Configure**. One firmware version is known, v1.01.
- **Four ROM files**, in `sound/yamaha/mu90/` or a folder of your choice:

| File | What | Size | SHA-256 |
| --- | --- | ---: | --- |
| `xs519d0.ic9` | program | 1,048,576 bytes | `1449f1f2307991299ca3e2ac3e5ef954b50d86f2eb720959fe6b2cb7d3dd897a` |
| `xs518a0.ic22` | wave ROM 1 | 4,194,304 bytes | `23b8594acf77a66399fcb0a40018ae9d8f6608be6fe80b452a27ff6f22ec6d8a` |
| `xs743a0.ic23` | wave ROM 2 | 4,194,304 bytes | `b5c084ce0618b0c91753f91b572535c1e5f2a9ae1e441085ea743dbfc6298de6` |
| `sin-table.bin` | a table inside the SWP30 | 65,536 bytes | `72e502cd78d2dd8580d318ad146715129f1e1567b9a1dac89a033f6772bf4f39` |

  The first three are MAME's `mu90` ROM set. `sin-table.bin` is in MAME's
  `swp30` set, which is not part of `mu90.zip`: copy it into the same folder,
  because the scan takes only a folder that holds all four.
- **It needs a fast PC.** The MU90 takes 3 ms of one processor core for every
  10 ms of sound on an Intel i7-12700K, six times what the MU50 takes. So it
  is rendered on a thread of its own and not on the emulation thread:
  - The sound is 10 ms later than the other models'. Those play each 10 ms
    block at the sound poll that ends it. The thread renders the block then,
    and the emulation thread plays it at the next poll: the sound card's
    mixer and the sound output are used on the emulation thread only. The
    start-up below and the host's own sound buffer are apart from this.
  - Each MIDI byte still reaches the unit at its own sample.
  - If the thread falls more than 100 ms behind, it leaves the oldest sound
    out and goes on with the newest. The log says so once: *the sound cannot
    keep up with the emulated machine and is being left out*. Fast forward
    does the same: the machine then runs faster than the unit can be played.
  - The MIDI of the time left out still goes to the unit, in order and as
    fast as it takes it. If more than 100 ms of MIDI is waiting (312 bytes at
    cable speed), new notes are left out too, with their Note Offs, until
    less is waiting. They would only be played when their time has long gone.
    Programs, controllers, SysEx and the end of every note that the unit is
    playing always go, so what comes next sounds as it should.
- **Start-up.** The unit needs 3.7 s of its own time before it plays; 86Box
  gives it 4.5 s, which take about 1 s. This happens on the thread too, so
  the machine starts at once. Until the unit is ready it is silent, and what
  the guest sends in that time is kept and played when it is, but for new
  notes with more than 100 ms of MIDI before them, as above. There is room
  for 8,192 bytes, what a MIDI cable carries in 2.6 s. Closing or restarting
  the device in that time waits for the start-up to finish, up to about a
  second.

The MU90 lacks saved battery memory, A/D input and the host connector.

- **Too many notes.** The firmware cannot play notes that come without a gap
  at cable speed. After four to five seconds of them it shows *MIDI Buffer
  Full!* and misses bytes, and then goes on. In MAME 0.289 it stays deaf: a
  note six seconds later is silent. The firmware tests port 9 after a missed
  byte, and MAME's driver leaves that port unconnected, which reads as "the
  line is down", so the firmware turns its MIDI receiver off. 86Box connects
  the port as MAME does on the MU50. What the pin is on a real MU90 was not
  looked up.

**How it differs from MAME.** MAME marks its MU90 as not working. 86Box
changes the output routing and parts of the SWP30 chip model.

- **The right side was silent.** The SWP30 has four analogue outputs. The
  firmware puts the left side on the first and the right side on the third,
  which a note panned hard to either side shows. MAME's driver plays the
  first and the second. 86Box plays the first and the third.
- **A loud click at every reset.** At power-on and at an XG, GM or GS reset
  the firmware sets its effects up again: it asks the chip to clear an
  effect's memory and, 46 to 52 ms later, loads that effect's program a
  second time while the program runs. For a sample or two, old and new
  instructions together stored a full-scale value in the memory, and the
  delay effect repeated it for seconds. MAME's chip model only logs the clear
  request. In 86Box the request empties the memory, and that memory takes
  only zeroes for the next 100 ms. The music is not touched by this: on the
  test song, 36 samples of 1.4 million differ, all of them the click and its
  echoes. How long a real chip takes to clear is not known, so the 100 ms
  are a choice.
- **Reusing a voice could close 86Box.** The firmware can set reverse playback
  before it replaces a compressed sound's address. 86Box keeps the last
  decoded samples during that transition. It also does this when switching
  from a long uncompressed note would require decoding more than 512 KiB of
  old data before the next note starts.
- **Some effects were silent or hissed.** Finishing the last register writes
  before the next sample restores variation effects such as Hall and Room.
  Separate delay indices remove hiss from insertion effects such as Chorus
  and Flanger. On the MU100 and MU100R, following the Lo-Fi program's jumps
  prevents a loud pop followed by silence.
- **Vibrato was twice as deep, and sharp.** MAME takes one bit too many of the
  chip's vibrato counter. In 86Box a note swings evenly around its own pitch,
  as far as on the older models.
- **Pitch slides stopped early.** 86Box models pitch changes from the
  firmware writes and compares them with the MU50. This restores the long
  fall of Synth Drum and the XG pitch envelope settings. The chip signals
  when each stage reaches its target so the firmware can start the next
  one. Without that signal, the MU90 trombone stayed 70 cents flat.
- **Fast vibrato ran slowly.** The low-frequency oscillator uses six speed
  bits. Reading only five reduced a viola’s vibrato from 6 Hz to 0.8 Hz.
- **The SWP30 is newer than MAME 0.289's.** It is MAME's file as of
  2026-10-31, with nine fixes to the chip that are in no release yet.

What was compared: with MAME 0.289's SWP30 and wiring in place, the MU90 gave
the same samples as `mame mu90 -nodrc` on the 20 s test song and the four
note patterns. `-nodrc` matters: MAME 0.289's two ways of running the
effects, its recompiler (the default) and its interpreter, do not give the
same output, and 86Box has only the interpreter. With the newer SWP30 and
the changes above there is nothing left to compare with until a MAME
release has them; the tests then hold the output as it was on 2026-12-25
(every note there on both sides, silent before the music and at the end).
Nobody has listened to it yet.

## MU100 and MU100R

The MU100 follows the MU90: the same SWP30 sound chip with three times the
wave ROM (1,267 voices), a faster CPU (H8S/2655) and a slot for a plug-in
board. The MU100R is the same unit for a rack, with two slots. Its firmware
is the MU100's: a voltage on one input tells the firmware which unit it is in.
**Not finished, like the MU90.** What is there:

- **Sound**, as two MIDI outputs under **Synthesizer / sound module**, each on
  a render thread of its own like the MU90's, with the same cost and the same
  behaviour when the PC is too slow.
- **Four firmware versions**, chosen as on the MU50: **Firmware** in the
  dialog lists the versions the scan found, and the choice is saved as
  `rom_revision`. With none saved, the newest in the folder is used.
- **Eight ROM files**: one program ROM, six wave ROMs and `sin-table.bin`
  (see the MU90). Both models take them from `sound/yamaha/mu100/`, or from a
  folder of your choice, which can be the same for both.

| Program ROM | Version | SHA-256 |
| --- | --- | --- |
| `xu50720.ic11` | v1.11, 99-Aug-03 | `5d9e56c654d251339ed8bb8d8dc6737e13efda4ee1466243e252ddecb285969e` |
| `xt714h0.ic11` | v1.06, 97-Oct-14 | `f7bda8804758931e9532ec912d79ddf603bcc12bbc4e3ee7b8a1d02185ee8c25` |
| `xt71420.ic11` | v1.05, 97-Sep-19 | `b49b8547794c3d8df6f361cd2c279997350d9390f64c601b62787362548c43f0` |
| `xt714e0.ic11` | v1.03, 97-Jul-25 | `01691431c9aaf9a88574fd4da9b2c1b5db47b94ab930872289689735337b8715` |

| Wave ROM | Size | SHA-256 |
| --- | ---: | --- |
| `xs518b0.ic34` | 4,194,304 bytes | `23b8594acf77a66399fcb0a40018ae9d8f6608be6fe80b452a27ff6f22ec6d8a` |
| `xs743b0.ic35` | 4,194,304 bytes | `b5c084ce0618b0c91753f91b572535c1e5f2a9ae1e441085ea743dbfc6298de6` |
| `xt445a0-828.ic36` | 2,097,152 bytes | `ec8e7ed1c574626b9f88752add3fb4cc56e79f3660b5ec4e33026ed635221cde` |
| `xt461a0-829.ic37` | 2,097,152 bytes | `b37afa4940816ed896980a77c0f2567557b0c7332ab9f6030e3023e3644dc8f3` |
| `xt462a0.ic39` | 4,194,304 bytes | `f697d0530bc5980b1233aa969c0958483f782fb3c3d1b275fd1e5c16eeedd7a2` |
| `xt463a0.ic38` | 4,194,304 bytes | `24a0489ee9b9a70eb525e15dde10f5a59fc322d96a6ad3f4a8e3c89930513f14` |

  Each program ROM is 2,097,152 bytes. These are the files of MAME's `mu100`
  ROM set; the versions and dates are the ones each program shows. The first
  two wave ROMs are the MU90's under other names.
- **Start-up.** The unit plays a note sent 4.4 s after power-on, on all four
  versions. 86Box gives it 5.5 s, on the thread, which take about 1.4 s.

What is missing: the plug-in boards (both slots are empty),
the battery memory, the A/D inputs and the host connector.

**Against MAME.** The MU100 has the MU90's newer SWP30 with the same
changes, so it clicks at no reset, and no release of MAME plays the
same. Its right side is where MAME has it, on the chip's second output. What
was compared, with MAME 0.289's SWP30 in place: firmware v1.11 gave the same
samples as `mame mu100 -nodrc` on the test song and the four note patterns,
and v1.03 on the song. On v1.06, v1.05 and the MU100R (`mame mu100r`) the
song differed from MAME's by at most 4 of 32,768, during 3 s each. Each of
those became the same as MAME's when one more timer was made to fire at one
moment: the CPU and the sound chip take turns in slices that end at every
timer, and a slice that ends between two samples can move one of the CPU's
writes to the chip by a sample. MAME has a timer at that moment which the
comparison lacked. Which one, I did not find.

## ROM installation

The DB50XG and DB60XG each need three files from their MAME ROM sets.
They share the two wave ROMs. For MU modules, see the model sections above.

| File | Board | Size | SHA-256 |
| --- | --- | ---: | --- |
| `xr253a0.ic7` | DB50XG program | 524,288 bytes | `a0eec6fe782f8b2e8e4278f1f6b1ea81ec67dcde6018df732cb6f0e238804c61` |
| `xr560b0.ic7` | DB60XG program | 524,288 bytes | `b42a83282b26f80e85fb5141bc4d9bfbf51544a1a2361c1c62bbdb27034e9e59` |
| `xq730b0.ic9` | both, wave ROM 1 | 2,097,152 bytes | `6d1745ab98a640c2f4da897a28bb001fd6a23fdad8b7eccd85b3f2856a06393c` |
| `xq731b0.ic10` | both, wave ROM 2 | 2,097,152 bytes | `d01b1d4b435dd4c06ff3ceff07bdb471f2bafb864e82561cf66ac9af04d75558` |

Put them in `sound/yamaha/db50xg/` or `sound/yamaha/db60xg/` under one of the
usual 86Box ROM roots, or keep them anywhere and let **Configure** find them:

- **Scan** checks file sizes below the ROM location and computes SHA-256
  only for files whose size matches a supported Yamaha ROM. It skips Roland
  sets. A daughterboard is found where one folder holds its three files under
  the names above. One folder with all four files serves both boards. Extract
  ZIP files before scanning. **OK** is unavailable during the scan.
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

Use the program ROM as dumped. The loader reads FB-01, MU5 and TG100 programs
directly and swaps the bytes of each 16-bit word for the other models.
ROM images are not distributed with the code.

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
  Every MIDI interface that 86Box emulates sends its bytes at the speed of a
  MIDI cable, which is also the speed at which a board takes them. So a queue
  does not fill in normal use. It can on a model with a render thread (the
  MU90, MU100 and MU100R), when the thread is behind and the guest sends a
  long stream of controllers. Then messages are lost, and the log says so
  once. A note, a controller or any other message of
  fixed length is taken only if all of it fits, so the board never gets part
  of one. A SysEx has no fixed length and can lose data. It is taken only
  with room for its end mark, and that room is kept until the guest ends it.
  So the board gets the end of every SysEx it has begun. The firmware takes
  each parameter of a SysEx when its value arrives, so the part before the
  loss has taken effect.
- **After a lost message the board is silenced.** The lost message may have
  been a Note Off, whose note would then sound until something else stopped
  it. So when a note, a controller or another channel message was lost,
  86Box sends All Sound Off to all 16 channels, between two of the guest's
  messages. All Sound Off ends the sound also while a pedal holds it, which
  All Notes Off does not. Losing all or part of a reset also triggers All
  Sound Off. All eight models accept GM System On. The seven XG models also
  accept GS Reset, XG System On and XG All Parameter Reset, even with
  trailing data. The MU90, MU100 and
  MU100R also reset on GS System Mode Set. On the MU100 and MU100R, a Voice Map
  change ends notes whether sent as a parameter change or a bulk dump.
  The DB50XG, DB60XG, MU10 and MU50 accept XG resets in bulk dumps. Losing any
  of these messages triggers recovery only on models where the message
  would have ended the notes.
- **That silence comes before anything new.** It needs 80 bytes of room, and
  it waits until 64 more are free. Until it has gone in, nothing new of the
  guest's is taken, not even a clock byte. Otherwise a guest that goes on at
  the speed of a MIDI cable, which is also the speed at which the board
  empties its queue, would take every byte the board gives back and the
  silence would never fit. The 64 spare bytes are two sound blocks of MIDI
  at that speed: without them such a guest would lose its next message at
  once and the board would be silenced again and again.
- **The hold pedal is let go after that silence**, on every channel but
  those where the guest's last word was a press. All Sound Off leaves the
  pedal where it is, and the lost message may have been what lets it go: its
  release (controller 64 below 64), a controller reset (controller 121) or
  a reset by SysEx. A pedal left down would hold every later note. So 86Box
  follows the guest's messages, whether the board got them or not: a press
  means down; a release, controller 121, any SysEx and any of 86Box's own
  commands mean up. A pedal wrongly taken for up loses only its sustain. A
  lost press is not made up for: it holds no note.
- **A change of device while the machine runs.** A board that is chosen or
  restarted in the middle of a 10 ms sound block starts in step with the
  guest: its first block is silent up to the moment it opened.
- **A failure of the emulation** stops the board, not 86Box. The board goes
  silent, a message gives the reason, and **Restart device** starts it again.
  A message about a failed start names the ROM files only if they are what is
  wrong.
- **Cost.** About 0.4 ms of host time per 10 ms of sound over the test song,
  and 0.8 ms in its busiest passage with all 16 channels playing (i7-12700K,
  measured outside 86Box). The board runs on the emulation thread.

## Notes that never faded or never ended

In MAME 0.289, notes on these boards can hold their level when they should
fade, and can play on after the key is released. There are two causes. Both
are fixed in `mame/sound/swp00.cpp`, and each SWP00 has its own switch for the
fixes (`set_hang_fixes`). The DB50XG, DB60XG, MU10 and MU50 enable both.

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

## Effects, compressed samples and vibrato of the SWP00

A third bit of the same switch corrects MAME's SWP00 in three more places. All
three are enabled on the DB50XG, DB60XG, MU10 and MU50:

- **Effects.** The main reverb and chorus, and the variation's choruses,
  echoes, gate and early reflections, Auto Pan and Distortion work as the
  firmware sets them up. What each makes of a click was compared with the
  MU90, whose firmware brings its own effects program.
- **Compressed samples.** Each byte of these is a step from the value before.
  MAME lost a little at every step, so that notes swung around a value far
  from zero: a trumpet's C5 by 61 % of its peak. They are now decoded as on
  the SWP30, and looped samples come back to the value they started from.
- **Vibrato.** Its depth now follows the pitch. Before, the modulation wheel
  was many times too strong on low notes and too weak on high ones.

Nobody has compared these with a real board.

## Implementation

`src/sound/midi_yamaha.cpp` is the 86Box device. `src/sound/yamaha/` is the
synthesizer core, and its `README.86Box` lists what comes from MAME and every
local change.

- 86Box holds each button state, including releases, for at least 100 ms
  of emulated time so the firmware can debounce the switches. Output gain
  applies directly to the rendered samples and bypasses the button queue.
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
- **The MU90's render thread** is in the device. The emulation thread never
  waits for it: the guest's bytes go through a fixed ring of 8,192 entries,
  each stamped with its sample, and a poll only counts one more finished
  block and wakes the thread. The thread hands the board at most 32 bytes
  ahead of time, so the fill of the ring tells how late the board's MIDI is.
  The emulation thread leaves late notes out: it follows every message
  anyway. The thread makes the synthesizer and renders a
  block when the guest has finished it. It does not play the block: it puts
  it in a second fixed ring, and the next poll passes it through the sound
  card's mixer and gives it to the sound output. The guest changes that
  mixer, and a reset takes it away, on the emulation thread, so no other
  thread may use it. A failure inside the thread is caught there and
  reported by the emulation thread.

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
| `YamahaPanel.*` in `sc55_panel_tests` | no | Model controls, gain after reopening, mode lamps, SELECT shortcuts, wheel wraparound, LCD meters, symbols and selection arrows |
| `DeviceRomOn.OnlyModulesHaveInteractivePanels` | yes | The daughterboards have no panel. The MU5 keyboard plays notes and selects functions with both OCT keys held. The MU10 POWER lamp flashes on a note. On the larger modules, PART and SELECT change the display, mode keys light the expected lamps and zero gain silences a note |
| `MultiPcm.*` | no | MU5 sample interpolation above the recorded pitch, silence at level 7F, tremolo speed and mean pitch with vibrato |
| `Swp00.*` | no | Each fix with it off, where the fault shows, and on: a release at every position within a sample, a quieter target after the decay, the next note's target left alone, an attack that never reads as dead. Two chips side by side keep their own setting |
| `MidiSerial.*`, `Core.*` | no | The MIDI transmitter's bit times, and the stand-in core's timers and memory map |
| `Device.*` | no | The 86Box device on a stand-in for the synthesizer: rendering up to each byte's time, host commands between messages, real-time bytes, a full queue, All Sound Off after a lost channel message (whole, once, and not after lost SysEx data), the hold pedal let go after it on every channel but those where the guest's last word was a press (a lost release, a lost controller reset and a lost SysEx all leave it up; running status; 86Box's own commands; a lost press not made up for), a guest that goes on at cable speed, with messages or clock bytes alone, not keeping the silence out and losing nothing once it is in, GM, GS and XG resets with and without trailing data, other SysEx messages with room for none, some and all of their bytes, GS System Mode Set, Voice Map and XG bulk resets on a full queue, leaving GS mode without triggering recovery, a port reset in the middle of a message, missing or wrong ROMs, a failed start that is not the ROMs' fault, a failed core, a restart, a restart 0, 5 and 9 ms into a sound block (also for a model with a render thread), the sound card's volume, the list of ROM files given to the settings |
| `H8TablesMatchTheirGenerator` | no | The checked-in opcode tables are what MAME's generator makes |
| `Runs/Board.WithoutFixes*` | yes | With the fixes off, ten runs give the same samples as MAME 0.289: a 20 s song and four note patterns on each board |
| `Runs/Board.WithFixes*`, `TwoBoards.*` | yes | Every note sounds and ends. The SWP00 fingerprints use the original hanging-note fixes alone to match the reviewed recordings. Two boards keep independent settings. |
| `Synth.TheSwp00Models*`, `Synth.TheSwp30Models*` | yes | With the effects fixes enabled, compare main and variation Hall, check distortion levels and Auto Pan, and test variation output, Lo-Fi switching and insertion chorus on the applicable models. Compressed sounds swing around zero. |
| `Synth.VibratoIs*`, `Synth.MainChorus*`, `Synth.PitchEnvelope*`, `Synth.EveryEffect*` | yes | All seven XG models are checked for vibrato depth, symmetry and speed, chorus pitch range, and the timing and final pitch of multi-stage slides. A chord through every effect type gives the reviewed output on the DB50XG and MU90 |
| `Synth.*` | yes | The core's interface: a live note, a held piano note that fades, all 61 drums of the standard kit ending, 3,000 consecutive MIDI bytes read within 320–360 µs on both daughterboards and the MU10, and within 320–400 µs on the MU5, any block size, wrong ROMs, a bounded queue, a contained fault |
| `RolandConfig.Yamaha*`, `RolandConfig.OkWaits*`, `RolandConfig.AFoundSet*`, `RolandConfig.AfterARefusedSet*`, `RolandConfig.ARepaired*`, `RolandRoms.FindsBoards*` | no | The settings, in `sc55_panel_tests` (`ctest -R '^Sc55Panel$'`): the dialog opens on the daughterboards, lists both boards, counts only Yamaha sets in a folder that also has Roland ones, keeps a saved board, takes a folder typed by hand, and once one board was found offers the other only with the manual options. **OK** is refused while a scan runs, at the first scan and at a later one, also after the choices are changed meanwhile. A found board whose program ROM has gone or become the other board's since the scan is refused, also with the other board whole in the same folder, and a folder given by hand is still taken. After such a refusal a scan that finds the set only in a subfolder, or not at all, leaves the model unchosen and **OK** off, also when the choices are shown again; the old folder does not come back as a manual one and no other board is chosen. The set can then be chosen where it was found, or the old folder by asking for the manual option. A set put back in place is chosen again by the scan, and a whole set that is only outside a new scan folder stays chosen as the saved folder. With `ROLAND_ROM_DIR` set, `RolandConfig.YamahaScanLeavesRolandImagesAlone` checks that a Yamaha scan of a folder with Munt and 88emu images reports the two boards only. The scan finds two boards that share their wave ROMs, in a folder each or in one folder, and not a board whose program ROM is the other board's |
| `Runs/Board.*/mu50_*`, `Synth.*`, `DeviceRom.TheMu50*` | yes, in `mu50/` | The MU50: eight runs against MAME 0.289 (five on v1.06, the song on the other three versions) with the fixes off, the same runs ending in silence with them on, a live note after the 8 s start-up, a board's program and another version's program refused, a guest note on each firmware through the device, and another version's program under the chosen file name refused by the device. Each of these asks only for the files it needs, the two wave ROMs included, so a library with MAME's three versions runs all but the v1.06 runs and one without a wave ROM skips the MU50. `Device.TheMu50*` and `RolandConfig.YamahaModule*` need no ROMs: which firmware the device loads (the one the settings name, else the newest there, no other in place of a named one that is missing, and none for a name the model does not have), and the dialog listing the versions found and saving the choice. `RolandConfig.ManualDefault*` and `RolandConfig.ASavedFirmware*`: **Manual / default** saves no version even after another was looked at, a saved version whose program ROM has gone is shown as unavailable and cannot be accepted, a saved version name the model does not have gets the advice to choose and keeps it after a scan and after Enter, and a saved version outside the scan folder stays chosen and is still checked at **OK** |
| `Runs/Board.*/mu90_*`, `Synth.TheSwp30Models*`, `Synth.TheMu90Hears*`, `Synth.*`, `*DeviceRomOnThread.*/mu90` | yes, in `mu90/` | The MU90: the test song and two note patterns give the output of 2026-12-25, with every note there and silence at the end (the comparison with MAME is skipped, see the MU90's section); a note panned hard left or right is on that side only; power-on, a GM, GS and XG reset and a reset in the middle of a chord leave silence, and the reverb works afterwards; a live note after the 4.5 s start-up; the same sound whatever the block sizes; three or wrongly ordered files and a wrong sine table refused; a new note heard after six seconds of notes at cable speed; and a guest note through the device on its own thread with no block left out |
| `Runs/Board.*/mu100*`, `Synth.TheSwp30Models*`, `Synth.TheMu100sWaveRoms*`, `Synth.*`, `*DeviceRomOnThread.*/mu100*`, `Device.TheMu100R*`, `Core.WordAddressed*`, `RolandConfig.YamahaModelsWithSeveral*` | yes, in `mu100/`; the last three no | The MU100 and MU100R: the test song on each of the four firmware versions, a note pattern on v1.11 and the song on the MU100R give the output of 2026-12-25 with every note there and silence at the end; panned notes and resets as for the MU90; a live note after the 5.5 s start-up on both models; files in the wrong order, seven files and another version's program refused, and the MU100's files accepted for the MU100R; each of the three pairs of wave ROMs read at every address where the sound chip's bus repeats it; a guest note through each device on its own thread from one shared folder, with the newest firmware version that is there complete. Without ROMs: the MU100R loads the MU100's files from the MU100's folder, both are on a thread and take the firmware the settings name; the memory map's mirrored word-addressed ROM and its 8-bit registers on half a word; the settings save a firmware choice for exactly the models of which the core knows several versions |
| `Device.TheMu90*`, `Device.AFailureOnTheMu90*` | no | The MU90's render thread on the stand-in: each byte reaches the synthesizer at the same sample as on the emulation thread and every block comes out in order, played by the emulation thread at the poll after the one that had it rendered; the sound card's mixer is used on the emulation thread only, also when a reset takes it away while the thread is inside a block; the device opens while the unit starts and keeps the guest's bytes until then; a thread more than ten blocks behind leaves the old blocks out, logs it once and loses no byte, and ten waiting blocks are all played; with more than 312 bytes waiting new notes are left out with their Note Offs, while programs, controllers, SysEx, clock bytes and the end of every playing note still go; during the start-up the ring takes twice what the unit's own queue holds without a loss, and past its 8,192 bytes it loses whole messages and the unit is then silenced once; a full queue in the unit delays bytes and loses none; a failure on the thread is reported once and the device closes; closing with blocks waiting or during the start-up; all four files are checked before a thread starts. The 40 device tests ran 30 times under ThreadSanitizer without a report, and all Yamaha tests pass under AddressSanitizer and UndefinedBehaviorSanitizer. The stand-in's ROM files are in memory: no test here needs room in `/tmp` |
| `DeviceRom.*`, `Models/DeviceRomOn.*`, `Models/DeviceRomOnThread.*` | yes | The device on the real core: a guest note on both boards, a SysEx that changes the sound, All notes off from 86Box, also after a port reset inside a SysEx, a restart in the middle of a message, the other board's program refused. The last two are one test for each model, so `ctest -j` runs the models side by side, and a model that is not in the library is reported as skipped. On the MU90, MU100 and MU100R, 1,025 bytes sent while the unit starts up, ending in the Note Off of a held organ note, all arrive and the note ends; and after 14 s of fast forward through 100 notes a second, with at most two blocks in 24 rendered, the MIDI has not piled up, nothing old is played and a new note sounds at once. On all eight models, with the hold pedals of two channels down, an organ note whose Note Off found no room in a full queue is silenced, and the next notes end after their own Note Offs on the channel whose pedal release was lost and on the one whose controller reset was lost. A note that the pedal alone holds is silenced when the only lost message is GM System On for the MU5 or XG System On for the other models, and also while the guest goes on for six seconds at cable speed without a gap. The `Synth.*` tests that run on whichever models are there are skipped, not passed, when there is none |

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
with the core alone 0.994). On 2026-12-25 DOOM II also passed on the MU50.
It recorded 142.07 s for 142.06 s emulated. The music went silent at zero
volume and returned when the volume was restored.

In the settings, on the hidden display, a scan of all four program ROMs listed
the MU50 with four firmware versions; v1.05 was chosen and saved, and the
machine went on with it without a message. **Manual / default** then saved an
empty `rom_revision`. With `rom_revision = v1.03` written into the file by
hand, the start gave the message that this model has no such firmware; the
dialog then showed v1.03 as unavailable with **OK** off and the advice to
choose a version, also after **Scan**, and v1.06 could be chosen and saved
in its place.

The MU90 was run the same way on 2026-12-25, with one difference: the
machine ran at its real speed, because a machine that runs as fast as the PC
allows would leave the render thread behind.

| Run | Result on the MU90 |
| --- | --- |
| Port writes | Sound begins 0.9 s after the machine starts and 0.9 s after the hard reset. Silent before the first note (peak 2,001 on both sides), the SysEx makes the note 15 times quieter, silent after the reset in the middle of a held note and half a SysEx, the note after it as loud as the first, silent at the end. 22.24 s recorded for 22.25 s emulated |
| MS-DOS 6.22 with MPUPLAY | 186.71 s recorded for 186.72 s emulated: no block was left out. Both sides play (peaks 10,645 and 11,123 in the test song). No clipping, no lost bytes, nothing in the log, silence after the demo. The loud and quiet parts of the test song fall where they do when the core plays it alone (correlation 0.998) |
| DOOM II 1.9 | Title, demo and level music play. With the music volume at nothing the output is all zeros, and the music comes back with the volume. All zeros from 3 s after Quit. 142.06 s recorded for 142.06 s emulated, no clipping, nothing in the log |

The MS-DOS run is where the clicks were found: before the change to the
SWP30's clear request the song began with a full-scale click and four more
followed at the start of the demo, each with seconds of echo. In the
settings, on the hidden display, the dialog opened on the saved ROM location
with *Found 7 ROM set(s)*; the MU90 was listed under **Synthesizer / sound
module** with the firmware **Auto-detect**, was chosen and saved
(`midi_device = mu90` and its `rom_path`), and the machine then started with
it at 100% speed and no message.

The MU100 (firmware v1.11) and the MU100R were run the same day, several
machines at once, each at its real speed:

| Run | MU100 | MU100R |
| --- | --- | --- |
| Port writes | Sound begins 1.4 s after the start and after the hard reset. Silent before the first note (peak 2,190), the SysEx makes it 16 times quieter, silent after the reset, the next note as loud. 22.25 s recorded for 22.25 s | The same (peaks 2,192 and 2,190) |
| MS-DOS 6.22 with MPUPLAY | 186.70 s recorded for 186.72 s, both sides (12,161 and 12,331), no clipping, nothing in the log, silent after the demo, correlation with the core alone 0.989 | 186.71 s for 186.72 s, both sides (12,535 and 12,495), no clipping, nothing in the log, silent, 0.987 |
| DOOM II 1.9 | All three songs. With the music volume at nothing the loudest sample is 3 of 32,768 (0 on the MU90). All zeros 3 s after Quit. 142.06 s for 142.06 s | The same |

With the MU100R saved, the MIDI menu of the running machine listed all six
Yamaha models with the MU100R marked. **Restart device**, and then a switch
to the MU90 from that menu, each ended the old render thread and started a
new one, with no message, and the machine ran on at 100%. With **fast
forward** on, the log got its one line that the sound cannot keep up; with
it off again the machine and the unit ran on. The same happened in the
port-write run with the machine not held to real time (16 s emulated in
3.3 s): 0.6 s of sound, the one log line, a clean exit. A PC that is really
too slow was not tried. Holding 86Box to one busy slow core did not imitate
one: something on this machine moves 86Box's threads back to the fast cores
within seconds.

After the device was changed for the Phase 4 audit (the render thread's
blocks are played by the emulation thread, the ring holds 8,192 bytes, and a
lost message is followed by All Sound Off), the three runs were repeated the
same day on the MU90, MU100, MU100R and DB50XG, four machines at a time. All
passed, with nothing in any log, so no message was lost and no silence was
sent:

| Model | Port writes | MS-DOS 6.22 with MPUPLAY | DOOM II 1.9 |
| --- | --- | --- | --- |
| MU90 | 22.24 s recorded for 22.25 s; first note 2,002, after the reset 2,002 | 186.71 s for 186.72 s; sides 10,663 and 11,015; correlation 0.998 | 142.05 s for 142.06 s; 0 with the music volume at nothing |
| MU100 | 22.25 s for 22.25 s; 2,192 and 2,190 | 186.71 s for 186.72 s; 12,269 and 12,985; 0.992 | 142.06 s for 142.06 s; 3 |
| MU100R | 22.24 s for 22.25 s; 2,193 and 2,190 | 186.72 s for 186.72 s; 13,148 and 13,081; 0.989 | 142.06 s for 142.06 s; 3 |
| DB50XG | 16.26 s for 16.25 s; 1,139 and 1,135 | 186.73 s for 186.72 s; 6,416 and 6,703; 0.996 | 142.07 s for 142.06 s; 0 |

The loudest samples of a song are not the same in every run of a model with
a render thread: the MU90 gave 10,645 and 11,123 before these changes. The
unit's own clock starts when its start-up ends, which the host decides to
within a 10 ms block, and the same notes come out a few percent louder or
softer depending on how long the unit has run before them. The core alone
shows it: one chord of strings after 100, 101, 102 and 105 blocks peaked at
5,042, 4,881, 4,843 and 5,119 on the left side. The DB50XG, which starts at
once, gave the same loudest sample of the demo (12,422) in every run.

After the fix for a lost release of the hold pedal, and again after the
silence was given its place before new messages, the port writes and the
MS-DOS run were repeated on the MU90 and the DB50XG: all four passed both
times, with the loudest samples of the table above and lengths within
0.01 s of it.

After the MU90's port 9 was connected and late notes were left out, all
twelve runs were repeated, up to seven machines at once. All passed, with
nothing in any log and lengths within 0.01 s of the emulated time. A real
fast forward was added: MS-DOS ran through the song and the first 95 s of
the demo at 7 times real speed, with a slower guest processor, and then at
real speed. The loudness of the next 20 s follows a normal run (correlation
0.95 on the MU90, 0.92 on the MU100), no later than in a control run in
which nothing could have piled up. No message was lost.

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
- On the SWP00, 86Box uses the firmware's delay lines for reverb and stereo
  echoes, separate modulation phases for Auto Pan and a 24-bit clipping
  threshold for Distortion, Overdrive and Amp Simulator. The exact drive
  levels still need comparison with a real board.
- The MU50 has no battery yet; see its section above.
- The MU90 has no battery either, cannot be compared with a
  MAME release as it is, and nobody has listened to it; see its section.
  On a PC too slow for it, sound is left out.
- The MU100 and MU100R are in the same state as the MU90, and have no
  plug-in boards.
- On models with an SWP30, the sound can differ by a few units in
  32,768 for a few seconds depending on the exact moments at which the
  emulation is stopped and started again, as it does between MAME and
  86Box. It cannot be heard.
- No save states.
- The settings dialog also lists the device type **MIDI card**, which has
  no Yamaha models. For a found board or MU90 its **Firmware** box says
  **Auto-detect**: each has one firmware.

## Licences

MAME's files and the stand-in core are under the BSD-3-Clause licence in
`src/sound/yamaha/LICENSE`; each of MAME's files names its authors. That
licence allows their use in 86Box as long as the notices stay. The ROMs
belong to Yamaha and are not part of 86Box.

The FB-01 uses Andre Weissflog’s Z80 core under the zlib licence in
`src/sound/yamaha/z80.h` and the existing ymfm library.
