# Chapmania (working name Weft)

A module-page synth firmware for the 1st Gen M-VAVE FM-1, built on [fm1-base](https://github.com/charlesvestal/fm1-base)
with Loom's wavetables, mutators (warps), filter and effects. The sound is laid out as modules. Pick one with a pad on
a controller (or a button on the FM-1) and its eight values follow on the controller's eight encoders, laid out on the
screen in the same 2 x 4 grid as the encoders.

**Status: 0.5.** Runs on Dan's FM-1 (0.2.3 on, 2026-12-05), in the host simulator and in the browser emulator.

## Modules (16 pads)

| Pad | Module | Pages | Values |
| --- | --- | --- | --- |
| 1 | OSC 1 | 1 | table, position, scan, semi, fine, mutate mode, mutate amount, level |
| 2 | OSC 2 | 1 | the same for oscillator 2 |
| 3 | OSC 3 | 1 | wave (sine, tri, saw, square), semi, fine, level, noise, noise colour, ring |
| 4 | MUTATE | 2 | mode (sync, bend, PWM, mirror, FM, fold, crush), amount, FM source, level, and the oscillator's table, position, scan, fine |
| 5 | MIXER | 1 | osc 1, osc 2, osc 3, noise, ring, drive, stereo spread, filter route |
| 6 | FILTER | 2 | filter 1: type (LP12, LP24, BP, HP, notch, LADDER: a four-pole transistor-style low pass that saturates and sings at full resonance), cutoff, res, drive, env amount, key track, LFO 1 amount, velocity; filter 2: type (off, LP, BP, HP), cutoff, res, route (series or parallel), env amount, key track |
| 7 | AMP | 1 | level, velocity, pan, spread, and ENV 1's attack, decay, sustain, release |
| 8 | ARP | 2 | on, mode, division, octaves, gate, tempo, latch, swing; ARP 2: ratchet (1-4x), chance, length (free or 1-16 steps), velocity (played, fixed, accent, rise, random) |
| 9 | ENV | 4 | delay, attack, hold, decay, sustain, release, destination, amount. ENV 1 is the amp's, ENV 2 the filters' |
| 10 | LFO | 4 | shape (sine, tri, saw up, saw down, square, S+H, drift), rate, delay, fade in, key sync, phase, destination, depth |
| 11 | MATRIX | 4 | 8 slots, two a page: source, destination, amount, via |
| 12 | MACROS | 1 | macros 1-8 (matrix sources) |
| 13 | FX | 4 | FX 1: chorus (mix, rate, depth, mode: chorus, ensemble, flanger, vibrato), phaser (mix, rate, depth, feedback); FX 2: delay (mix, time, feedback, tone, mode: ping, stereo, mono), tape (wow, flutter, saturate); FX 3: reverb (mix, size, tone, mod, freeze, shimmer, pre-delay, low cut); FX 4: lo-fi (bits, decimate), width, EQ (low, mid, mid freq, high) |
| 14 | VOICE | 1 | mode (poly, mono, legato), glide, bend range, drift, voices (1-8), transpose, tune, and the audio load |
| 15 | PAGE < | | the page before |
| 16 | PAGE > | | the page after |

Tap a pad to go to its module; tap it again for the module's next page (ENV 1 > 2 > 3 > 4). Besides the matrix,
ENV 1-4 and LFO 1-4 each have one destination and amount of their own (pitch, osc pitch, wavetable position, mutate
amount, cutoff 1 and 2, res, noise, level, pan). The mod wheel (CC 1) deepens LFO 1.

## The Launchkey (MIDI)

| Channel | What | Job |
| --- | --- | --- |
| 15 | notes 36-43 | top row of pads: OSC 1, OSC 2, OSC 3, MUTATE, MIXER, FILTER, AMP, ARP |
| 15 | notes 44-51 | bottom row: ENV, LFO, MATRIX, MACROS, FX, VOICE, PAGE <, PAGE > |
| 15 | CC 21-28 | encoders 1-8: the page's eight values. Relative (64 = no change) or absolute (0-127): Weft tells them apart |
| any other | notes, bend, CC 1, CC 64 | play, pitch bend (VOICE's range), LFO 1 depth, sustain |
| any | program change | preset 1-32 (16 factory, 16 user) |

Weft sends the pads' colours back on channel 15 (the module shown bright, the others dim, by family), as note-ons on
the pads' notes. They reach the Launchkey only through a computer or a USB MIDI host box. The custom mode file for
Novation Components is in `docs/launchkey/`.

## The FM-1's own panel

| Control | Job |
| --- | --- |
| HOME | OSC 1 > 2 > 3 |
| EDIT | MUTATE 1 > 2 |
| GLO | MIXER |
| SEL | FILTER 1 > 2 |
| REC | AMP |
| ARP | ARP > ARP 2 |
| ENV, LFO | ENV 1-4, LFO 1-4 |
| FX | FX 1 > 2 > 3 > 4 |
| SELECT | every page in turn (MATRIX, MACROS and VOICE too) |
| SEQ | K1-K4 turn the top row or the bottom row of the grid (the row lit on screen) |
| K1-K4 | that row's four values |
| ALGO | filter 1's cutoff, from any page |
| PRESET | the presets |
| PLAY | the arpeggiator on and off |
| SAVE | tap: keep the sound. Hold SAVE and press white key 1-16: store it as USER 1-16 |
| OCT- / OCT+ | octave |

## Building

From the repository's root:

    python3 fm1-base/tools/build.py weft --host     # the simulator
    weft/build/host/chapmania_host weft/tests/basic.txt weft/build/host
    python3 fm1-base/tools/build.py weft --web      # the browser emulator (needs emcc), with Web MIDI
    python3 fm1-base/tools/build.py weft            # the FM-1 package: weft/build/weft.fwsc

Weft keeps its settings at 0xC0000-0xC5FFF, apart from Loom's (0xD0000-0xDBFFF), so going between the two keeps both.
Before flashing anything, back up the whole flash with [M-Flasher](https://github.com/jvitkauskas/m-flasher).

## Licence

MPL-2.0, as Loom, fm1-base and felucca-bsp.

## Arpeggiator modes

UP, DOWN, UP DOWN (ends once), ORDER (as played), RANDOM, CHORD, DOWN UP, UP DOWN+ (ends twice), REV ORDER, WALK (a
random step up or down), SHUFFLE (each note once a round, new order each round), CONVERGE (outside in), DIVERGE (inside
out), PINKY (alternates with the top note), THUMB (alternates with the bottom note), SKIP (1 3 2 4 ...), CRAWL (1 2 3, 2 3
4, ...), OCT ECHO (each note then its octave), BASS CHORD (the lowest note, then the rest as a chord), RAND OCT (up, each
note in a random octave), STRUM (the chord rolled upward), SPIRAL (up, each round starting one note higher).

Saves from Weft 0.1 still load in 0.2: the new values take their defaults.

## Encoder bank 2 (the FM-1's own knobs)

Channel 15, CC 52 to 59, relative or absolute like bank 1:

| Encoder | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Does | PRESET | ALGO (filter 1 cutoff) | SELECT (pages) | filter 1 resonance | tempo | arp mode | reverb mix | delay mix |

MIDI start or continue turns the arpeggiator on, stop turns it off (any channel).

## Presets

PRESET (or encoder bank 2's first encoder) steps through 160 sounds: Loom's 128 first, in its 8 banks of 16 (PADS 1-4,
KEYS, BELLS, LEADS, DRONES), then Weft's own 16, then the 16 user slots. Program change 0-127 picks Loom's sounds by
the same numbers as in Loom. The Loom sounds are converted by `weft/tools/loom_presets.py` from `tools/presets.py`
(run it from the repository's root after changing Loom's sounds); they set the delay's tempo to 120 BPM, as in Loom.

## Startup and battery

At power-on (about 7 s; any key, button or pad skips it) eight threads weave in and braid together, the sixteen module
pads light up as on the controller, the name comes up a letter at a time, then the pads chase and it all fades. The battery shows top right: three bars, orange at one, red when empty, blue
and full on USB power.

## Mod matrix and macros

Eight slots on MATRIX 1-4, two a page. Each slot: SOURCE, DEST, AMOUNT (-64..63) and VIA, a second source that scales
it (for example LFO 1 to CUTOFF 1 via MOD WHEEL: the wheel brings the wobble in).

Sources: LFO 1-4, ENV 1-4, VELOCITY, KEY (the note, centred on middle C), MOD WHEEL, PRESSURE (channel or key
aftertouch), BEND, RANDOM (one value a note), MACRO 1-8. Destinations: pitch, oscillator 1 and 2 pitch, wavetable
positions, mutate 1 and 2, cutoff 1 and 2, resonance, noise, level, pan, oscillator 1-3 levels, and the reverb's and the
delay's mix (these two follow the LFOs, the wheel, pressure, bend and the macros, not a single note's sources).

MACROS: eight knobs, 0-127, that do nothing until a matrix slot uses them as its source; a macro can drive several
slots at once.

## Visuals

Tap VOICE twice for VISUALS: the whole screen under the header shows the sound, 30 frames a second. Encoder 1 picks
the visual: SCOPE (the wave, steadied, with fading traces), ORBIT (the wave against itself a moment later: loops and
knots that turn), SPECTRUM (48 bands, mirrored, with falling peaks), RINGS (a ring for each note or arp step,
spreading out), WEAVE (eight threads swung by the LFOs and envelopes), STARS (a starfield the sound speeds up).
Encoder 2 COLOUR (0: the modules' colours, else a hue), 3 GAIN, 4 SPEED. Changing preset leaves them as they are.

## MPE (0.7)

VOICE pad three times opens the MPE page. MPE ON makes MIDI channels 2 to 1+MEMBERS (MEMBERS 1-13, so
channels 2-14) member channels: each note there has its own pitch bend (NOTE BEND, in semitones, default 48),
pressure (channel pressure or poly AT) and slide (CC 74). Channel 1 stays the master channel (bend, wheel,
sustain, pressure for every note); channel 15 stays the Launchkey's. In the matrix, PRESSURE and SLIDE read
the note's own values; PRESS TO / SLIDE TO give each a quick route of its own (defaults: cutoff 1, OSC 1
position). The MPE set-up is kept across presets, like the visuals; the two routes are saved with the sound.
Outside MPE, CC 74 on any keyboard channel is the slide for every note.

## FM engine and 16 more presets (0.9)

Oscillators 1 and 2 have a TABLE past the 16 wavetables: FM. A sine modulator (its own FEEDBACK) bends a sine
carrier; POSITION is the FM index, so everything that moves POSITION (SCAN, LFOs, envelopes, the matrix, MPE
pressure) moves the brightness. Press the OSC pad again for OSC 1 FM / OSC 2 FM: RATIO (0.5 to 13, with 1.41,
2.76 and 5.4 for bells) and FEEDBACK. The index is held down where its sidebands would pass ~18 kHz.
The wavetables are now stored packed (each darker copy only as long as its harmonics need,
tools/pack_wt.py -> wt_packed.h): the same sound in about 200 KB less flash.
Chapmania 17-32 are new presets for FM and the ladder: FM E-PIANO, FM GLASS PAD, DEEP BELLS, LADDER DRIFT,
LADDER BLOOM, FM DRONE, PRESSURE GLASS (MPE), FM CHOIR, BREATH FLUTE, METAL RAIN, MACRO MORPH, SOFT ACID,
TINE STACK, SLOW BLOOM, NIGHT KEYS, VAPOR VOX. Page numbers after OSC 1 move up by one or two.

## STRING, RESONATOR, 64 user slots (0.10)

Two more engines on OSC 1 / OSC 2's TABLE, after FM; the OSC pad's second page (OSC n ENGINE) shows each one's own
three. STRING: a plucked string (Karplus-Strong): POSITION how bright it stays, DECAY, PICK (where it is plucked),
TONE (the pick's brightness). RESONATOR: noise struck or blown through four tuned partials: POSITION morphs the
tuning (string, wood bar, handpan, bell, glass), DECAY, EXCITE (a strike .. a bow or breath), BRIGHT.
64 user slots (USER 1-64): SAVE + white key stores into the 16 of the user bank you are on (USER 1-16 from any
other preset). They live in five store objects at 0xC2000-0xCBFFF; 0.9's 16 move over on the first start.
Chapmania 33-48: NYLON DUSK, HARP LIGHT, KOTO RAIN, DULCIMER DRIFT, SOFT MARIMBA, HANDPAN DREAM, TEMPLE BELLS,
GLASS HARMONICS, BOWED METAL, BREATH PIPES, KALIMBA, STRING AND GLASS, PLUCK CASCADE, BELL RAIN, BOWED STRINGS,
PRESSURE PANS.

## Seven more engines and 16 more presets (0.11)

TABLE now runs on past RESONATOR. Each engine's three own controls are on OSC n ENGINE; turning TABLE to an engine
sets them to a sensible start.

| Engine | POSITION | Controls |
| --- | --- | --- |
| SUPERSAW | detune (7 saws) | MIX (centre vs sides), SUB, DRIFT |
| PHASE | how far the phase is bent | SHAPE (saw, square, pulse, reso saw, reso tri), FOLD, SUB |
| CHIP | pulse width (12.5, 25, 50, 75 %) | BITS, ARP (off, octave, major, minor), NOISE |
| CHORD | which chord (octaves, fifths, sus4, major, minor, maj7, min7, add9, open 9, cluster) | WAVE (sine to saw), SPREAD (voicing), DETUNE |
| E-PIANO | hardness of the hammer | TINE, BARK (velocity bite), DECAY |
| ADDITIVE | brightness (8 partials) | ODD/EVEN, STRETCH, SHIMMER |
| FORMANT | the vowel (a, e, i, o, u) | BREATH, SIZE, SOFT |

Chapmania 49-64: DREAM SAWS, SAW CATHEDRAL, CZ BRASS, RESO SWEEP, FOLD GLASS, 8-BIT LULLABY, CHIP ARPS, CHORD MEMORY,
MINOR NINES PAD, TINE PIANO, DUSTY RHODES, ORGAN DRAWBARS, HOLLOW SHIMMER, HAZE CHOIR, SOFT MONO BASS, WOODEN MALLETS.
User slots now start at preset 192 (USER 1); saved user sounds keep their slot.

## DRUM KIT, odd noises, moving pictures (0.12, 0.12.1)

DRUM KIT is the last TABLE value. The key picks the drum, 24 over two octaves, repeating every two octaves:

| Key | C3-B3 (electronic kit) | C4-B4 (hand drums) |
| --- | --- | --- |
| C | KICK | DJEMBE BASS |
| C# | RIM | DJEMBE SLAP |
| D | SNARE | DJEMBE TONE |
| D# | CLAP | CONGA SLAP |
| E | LOW TOM | CONGA LOW |
| F | MID TOM | CONGA HIGH |
| F# | CLOSED HAT (cuts the open hat) | BONGO LOW |
| G | HIGH TOM | BONGO HIGH |
| G# | OPEN HAT | TABLA NA |
| A | RIDE | TABLA GE (its pitch rises) |
| A# | COWBELL | SHAKER |
| B | SUB BOOM | UDU |

POSITION tunes the whole kit (+-12 semitones, shown as ST), DECAY stretches or shortens every drum, SNAP sets the
noise and click, HUMAN varies each hit's tuning and level a little. All synthesised, no samples.
Chapmania 65-72: 909 KIT, HAND DRUMS, DEEP ROOM KIT, LOFI BEATS, DUB PERCUSSION, DRUM CIRCLE (hold some hand drums:
the arpeggiator plays them at random, latched), TABLA DREAMS, GHOST KIT. 73-80, odd noises and foley: RAIN ON GLASS,
RADIO STATIC, ALIEN CHATTER, CREAKING HULL (play low), BOWED SCRAP, HOLLOW WIND, BROKEN MACHINE, BUBBLE STREAM
(RAIN, MACHINE and BUBBLE run the arpeggiator latched: hold a chord).
Every engine now draws its own moving picture on the OSC pages (the FM modulator circling, the string shaking, the
bars ringing, the saws drifting, the drum head rippling with the drum's name, and so on).
User slots start at preset 208 (USER 1).
0.12.1: the drums were too hot for the master's soft clip (it distorted them, the kick and congas most); the kit is
now about 8 dB lower. A drum voice is freed once its drum dies away, even with the key held.
0.12.2: the kit ran the FM-1 out of time (AUDIO LOAD near 90 %, voices shed). It now renders each drum a block at a
time, works out its set-up only when something changes, skips the noise and click once they have died away, skips
the filter when a kit's filter is wide open, and frees a drum's voice at -60 dB. On the host it costs about a
quarter of what 0.12 did, less than a six-voice supersaw pad.

## Bank jump, drum tuning, WIND, ambient pads (0.13)

- **Bank jump.** Turn PRESET fast (on the FM-1 or the Launchkey's bank-2 PRESET encoder), or turn it with SAVE held,
  and it jumps a bank of 16 at a time: Loom's eight banks, Chapmania 1-16, 17-32 and so on, then the user banks.
  (SAVE let go after a jump saves nothing.)
- **Each drum's tuning and level.** On OSC 1 ENGINE with DRUM KIT, SEMI, FINE and the OSC 1 level become DRUM (which
  drum; playing one selects it), DR TUNE (+-12 semitones) and DR LEVEL (off, -16 dB .. +4 dB). Saved with the sound.
- **WIND** (the last TABLE value): breath through a pipe. POSITION from all air to a pure tone, BREATH, CHIFF (the
  puff at the start of a note), FLUTTER (a slow wander in pitch and breath).
- Chapmania 81-96, long slow pads: LID DRONE, BREATHING ORGAN, AIR PIPES, FOGHORN CHOIR, TIDAL CHORDS, GLASS
  CATHEDRAL, SLOW BRASS SWELL, DISTANT STRINGS, MEMORY TAPE, UNDERWATER HYMN, WINTER LIGHT, HALO DRIFT, SUNKEN BELLS,
  WIND OVER WATER, ETERNAL CHORD, NIGHT BLOOM (the mod wheel opens its vowel). User slots start at preset 224.
- ADDITIVE with STRETCH turns its partials by rotation instead of working out sines: about a third of the cost.
- 0.13.1: the new pads were too heavy for the FM-1's processor (silence, fuzz, dropouts). Each now uses one of the
  newer engines and a wavetable.

## Faster sound code (0.13.2)

- The loops that work out each sample (the voices' oscillators and filters, the newer engines, the drum kit, the
  effects and the master) now run from the FM-1's internal RAM instead of the flash, so they no longer wait on the
  flash's cache. The calculations are the same: the host renders are bit-identical to 0.13.1. About 21 KB of the
  32 KB RAM code area is used.

## RAM or flash, a steadier meter (0.13.3, a test build)

- MPE page (VOICE pad three times), cell 4: CODE, RAM or FLASH. It switches where the per-sample loops run
  (weft/engine_hot.inc is compiled twice), while you play. The sound is the same either way.
- VOICE page: LOAD AVG (about a second) and PEAK (the last 3-4 seconds), with a tick on the bar at the peak. Switching
  CODE starts both over.

## Heavy sounds hold fewer notes (0.13.4)

- The FM-1 measures how long each block of sound takes. With no note sounding that is the fixed part (mostly the
  effects); with notes, each note's share. A new note takes a free voice only while the total stays under about two
  thirds of the processor; otherwise it replaces the oldest note (a released one first). So a heavy pad holds fewer
  notes instead of overloading, and a light sound keeps all of them. The VOICE page shows LIMIT n when the limit is
  below the VOICES setting. (Not on the host or the emulator, whose renders stay the same each run.)
- Speed-ups with the same sound: SUPERSAW's steps and gains worked out once a block (about a quarter cheaper a note),
  the ladder filter's coefficients once a block, the reverb's delay reads without a divide. Renders are identical
  except the ladder filter (at most one step of 16-bit in the test).

## MIDI channels, two FM-1s (0.14)

- MIDI page (VOICE pad four times): KEYS CH, OMNI (the default) or 1-16, and CTRL CH, the Launchkey's pads and
  encoders (15 by default). Kept across presets and saved. With KEYS CH set, notes, program changes and the rest on
  other channels are left for the other FM-1 (MPE member channels still play when MPE is on).
- Two FM-1s on one USB host: give each its own KEYS CH and CTRL CH (for example keys 1 and 2, control 15 and 16).
  Launchkey custom modes for control channel 16: FM2-Modules-ch16.syx and FM2-Encoders-ch16.syx (the channel-15
  files with the channel changed). When a unit's control channel speaks after a pause, it redraws the Launchkey's
  pad lights and screen (the other unit may have drawn on them).
- The note limit (0.13.4) now counts the time spent reading MIDI (an MPE controller sends a stream of pressure and
  slide) and keeps more headroom (60% instead of 68%).

## Scales for the keys (0.15)

- SCALE page (the ARP pad three times): KEY MODE, ROOT and SCALE, kept across presets and saved. They act on every
  key: the controller's (on KEYS CH, MPE member channels too) and the FM-1's own.
- KEY MODE: OFF; SNAP (the nearest note of the scale, the lower of two as near); SNAP UP; SNAP DOWN; FILTER (notes
  outside the scale play nothing); EASY (the white keys play the scale in turn, middle C its root; black keys
  nothing); ALL KEYS (every key the next note of the scale, middle C its root).
- Scales: MAJOR, MINOR, HARM MINOR, MEL MINOR, DORIAN, PHRYGIAN, LYDIAN, MIXOLYDIAN, LOCRIAN, MAJ PENTA, MIN PENTA, BLUES, MAJ BLUES, WHOLE TONE, DIM HALF, DIM WHOLE, HUNGARIAN, DBL HARMONIC, PHRYG DOM, LYDIAN DOM, ALTERED, NEAPOL MAJ, NEAPOL MIN, PERSIAN, ENIGMATIC, BHAIRAV, HIRAJOSHI, IN SEN, IWATO, KUMOI, PELOG, YO, EGYPTIAN, LYDIAN AUG, PROMETHEUS, MAJOR 6TH, MAJ TRIAD, MIN TRIAD, SUS 2, SUS 4, MAJ 7TH, MIN 7TH, ADD 9, FIFTHS, OCTAVES, CHROMATIC.
- Two keys that land on one note hold it until both let go; a note held while the scale changes lets go as it began.
- A module's pages no longer need to sit side by side in the page list (SCALE is the ARP pad's third page).
- 0.15.1: 0.14 and 0.15 read three leftover bytes at the end of an older saved sound as KEYS CH, CTRL CH and the
  KEY MODE (on Dan's FM-1: keys on channel 2 only, the Launchkey's channel 15 ignored). Saves now keep their count
  (WFS2); from an older save only the values 0.13 had are read, so the channels come up OMNI and 15, the scale OFF.
  The MIDI and scale settings are kept with the sound when SAVE is tapped.
- 0.15.2: many presets went past the master's soft clip with two to four notes (peaks 1-3.6 before it), which
  distorted chords. A limiter now sits before the soft clip: it turns the whole sound down smoothly when it passes
  0.65 (instant attack, about 190 ms release), so a single note sounds as before and chords no longer distort.
- 0.15.3: the note limit followed the average load, but the peaks (about one and a half times the average) are what
  overload. Its estimates now rise at once with a heavier block and fall slowly, and the limit is set against 78% of
  that peak. The emulator and host are unchanged (no limit there).
- 0.15.4: 0.15.3 still crackled. The note limit timed only Chapmania's own render; the meter (and the overload)
  is the whole audio interrupt, with the platform's work and interrupts that cut in. The limit now takes the larger
  of the two. The VOICE page also shows LATE n: audio blocks that came too late since the start (the crackles).
- 0.15.5: the newer engines (E-PIANO, ADDITIVE, FORMANT, CHORD, PHASE, WIND, FM, the drum kit) worked out every
  sine sample by sample with a polynomial, a long chain of steps each waiting on the last, which is slow on the FM-1.
  They now read a 2048-point sine table (8 KB of RAM) between two points, as accurate as before (host renders differ
  by at most 1 in 32768). E-PIANO's two decays are a step a sample instead of an exp2 each, its two sines (always in
  step) share one phase, and its tine stops once it has died away under -80 dB. ADDITIVE works its STRETCH ratios out
  only when STRETCH moves. The filters' divide is done once a block instead of every sample; the tape saturation
  and lo-fi multiply instead of divide. Dying tails no longer reach denormal numbers (slow on some processors): the
  reverb and chorus carry a floor at -360 dB and the filter and resonator states are flushed once a block.
- 0.15.6: the FM-1's second core now renders about half the sounding voices (every other one) in each sub-block
  while the first renders the rest and then the effects (fm1.toml cpu2, cpu2_fallback: a second core that fails is
  given up for one core until power-off, never a restart). The voices' sums are integers, so the result is the same
  as one core's. The note limit counts the voices a core carries. The VOICE page shows 2 CORES or 1 CORE beside the
  version. The sine table moved to the pool (RAM .bss was nearly full).
- 0.15.7: TINE PIANO, DUSTY RHODES, HOLLOW SHIMMER and HAZE CHOIR rebuilt on wavetables (Dan asked: they were the
  heaviest). The e-pianos on TINE and WARM with envelope 3 on the position and envelope 2 on the filter for the
  strike; HOLLOW SHIMMER on HALO and CHIME an octave up, drifting; HAZE CHOIR on CHOIR and VOCAL with the vowel
  drifting. Effects unchanged. On the host a voice of each now costs about what a drone's does.
- 0.16: the wave editor. Four user waves, USER 1-4 at the end of an oscillator's TABLE list, each two frames (A at
  POSITION 0, B at 127; the sound moves between them as with any wavetable) of sixteen harmonics. The OSC 3 pad's
  next pages: WAVE 1-8 and WAVE 9-16 (each encoder a harmonic's level, 0-127) and WAVE TOOLS: WAVE (which of the
  four), FRAME (A or B), FROM and FROM POS (a factory table and where in it), COPY IN (turn right: that frame's
  harmonics into the frame being edited), SHAPE (turn: a starting shape: saw, square, triangle, sine, organ, hollow,
  bell, bright, octaves), A / B (right: A copied to B; left: B to A), PLAY ON (right: oscillator 1 plays this wave;
  left: oscillator 2). The picture shows the frame's harmonics and both frames' waves. The four waves are the same for
  every sound and saved on their own two seconds after an edit (store object OBJ_WAVES at 0xCC000); a sound keeps
  which USER wave it plays. Each frame is drawn to the same level, band-limited like the factory tables (a 256-point
  cycle, then 64, 32, 16), and costs what a wavetable does. Test weft/tests/wave.txt.
- 0.17: Chapmania becomes a wavetable synth (Dan: one engine per unit; the physical models, E-PIANO included, go to
  the second FM-1's own firmware). STRING, RESONATOR, WIND, DRUM KIT and E-PIANO are gone. Kept: the 16 wavetables,
  FM, SUPERSAW, PHASE, CHIP, CHORD, ADDITIVE, FORMANT and USER 1-4. Turning TABLE skips the removed numbers. A saved
  sound that used one loads on a wavetable in its place (STRING and E-PIANO on table 9, RESONATOR on 15, WIND on 11,
  DRUM KIT on 0; eng_sub in engine.c, tables_fix in app.c). Presets that used them were rebuilt on wavetables under
  the same names: 33-48, 64 WOODEN MALLETS, 73 RAIN ON GLASS, 77 BOWED SCRAP, 79 BROKEN MACHINE, 82 BREATHING ORGAN,
  83 AIR PIPES, 89 MEMORY TAPE, 91 WINTER LIGHT, 93 SUNKEN BELLS, 94 WIND OVER WATER. The eight kits (65-72) are
  replaced by wavetable sounds: SCAN TIDES, GROWL SWEEP, SYNC GLASS, BENT CHOIR, MIRROR ORGAN, FOLDED BRASS,
  PWM DUSK, CRUSHED HALO. The DR TUNE/DR LEVEL parameters stay in saved sounds but do nothing. RAM .data+.bss
  93.8 -> 57.9 KB (the string buffer, kit and resonator state), RAM code 23.9 -> 19.6 KB. Tests drums, wind and
  engines (string/resonator) removed; engines3 and pictures follow the new engine list.
- 0.18: wavetable depth and more effects (Dan: "go nuts on FX and reverb, choice-wise").
  - Eight new wavetables after Loom's sixteen (weft/tools/gen_wt_extra.py -> wt_extra.h, packed like the others,
    96 KB of flash): AIR (breath, an airy band rising), TUBE (a sine driven into soft clipping), SYNC (a hard-synced
    saw, 1x to 4.5x), FOLD (a sine folded back), HOLLOW (odd harmonics passing to even), SPECTRA (each frame its own
    sparse spectrum), FLUTE (breathy, overblowing to the octave), SWEEP (a saw through a resonant low pass opening).
    Their TABLE values are 32-39; TABLE turns through all 24 wavetables first, then the engines, then USER 1-4.
  - User waves have four frames, A-D (A at POSITION 0, D at 127). FRAME picks A-D; COPY TO copies this frame to the
    next (right) or the one before (left). A 0.16-0.17 set loads with its A and B as A and D, B and C between. The
    waves moved from the pool to RAM .bss (room freed in 0.17).
  - Reverb TYPE (FX 3, bottom row, where FREEZE was): HALL (as before), ROOM, CHAMBER, PLATE, CATHEDRAL, CLOUD (all
    four lines wobbling), BLOOM (the pre-delay fed back on itself: the tail swells), DARK, INFINITE (a tail that
    hardly dies while the sound still feeds it). The same network set differently; CLOUD and BLOOM cost about 7% more
    of the effects' time, the others nothing.
  - Delay MODE adds DIFFUSE (ping-pong, each repeat through an allpass: a wash) and WIDE (the right side's repeats at
    three quarters of the time).
  - FX 5 page (FX pad a fifth time): FREEZE (moved here), DUCK (the delay and reverb pushed down while the dry sound
    is loud, back up in about 0.3 s), MOTION (TREMOLO, AUTO-PAN, PULSE: a soft gate), RATE (0.05-12 Hz), DEPTH, and
    the reverb and delay mix and width again. New parameters P_RV_TYPE..P_MO_DEPTH (NPARAM 255) are the sound's;
    P_MIDI_KEYS..P_KEEP2_END stay global. Older sounds load with HALL and the rest off: they sound as before (host
    wav bit-identical on a reverb and delay preset).
  - Tests xtables.txt, fx5.txt; pictures, fm, engines2, engines3 follow the new TABLE order.
- 0.19: the FM-1's keys light for every note sounding: played on the keys, by the arpeggiator or from any MIDI
  source, each folded by octaves onto the 27 keys from the keyboard's octave (eng_note_keys); held notes bright,
  notes fading in their release at the middle level. KEY LIGHTS on the VISUALS page (VOICE pad twice; kept across
  presets): PLAYED (as before: the keys pressed), NOTES (the default), and casino-style patterns on the dim layer
  under the notes: MARQUEE (every third key stepping along), SPARKLE (keys twinkling at random), BOUNCE (a light
  running up and down), JACKPOT (a marquee, the whole row flashing at each arpeggiated note). P_LIGHTS is the last
  parameter (NPARAM 256 = USER_PSIZE: no room for more without a new user-slot layout); IS_KEPT() names the
  parameters a preset leaves alone. Test lights.txt.
- 0.19.1: Dan, through a CME H2MIDI Pro: the Launchkey's pads worked only part of the time. A pad press is now only
  a high value (the Launchkey sends 127); values 1-99 on the pads' notes and CCs are ignored. Chapmania's own pad
  colours (51 and under, sent as notes and CCs on the control channel) coming back through a MIDI box's routing read
  as presses of other pads before, switching pages by themselves. Test pad_echo.txt.
- 0.19.2: Dan: FM1-A (KEYS CH 1) still played the Launchkey's channel 2 (meant for FM1-B). MPE on lets its member
  channels (2 to MEMBERS + 1) play whatever KEYS CH says, and MPE is kept across presets, so it stays on from the
  K-Board's set-up. The MIDI page now shows MPE and MEMBERS too (cells 3, 4) to turn it off there. Test mpe_ch.txt.
- 0.19.3: Dan: with the Launchkey in FM1-B's mode (ch 16), FM1-A still wrote its names to the Launchkey's screen.
  Encoder or pad CCs heard on a channel that is neither this unit's CTRL CH nor its KEYS CH mean the Launchkey is
  in another unit's mode: Chapmania clears its eight encoder texts once and sends no screen text or pad colours
  until its own control channel speaks again, then draws everything afresh. Test lk_away.txt (see midi_out.txt).

## MIDI clock

Incoming MIDI clock (any port; 24 ticks a beat) sets the tempo of the arp and the tempo-synced delay, and the ARP page
shows it. About 500 ms after the last tick the unit goes back to its own TEMPO setting. Start and stop still turn the
arp on and off. The arp's steps follow the clock's tempo, not its exact tick positions. Test: `tests/clock.txt`.
- 0.19.5 (on 0.19.4's clock follow): from Dan's hardware via the KEE thread: the Launchkey's pads send their
  velocity (often under 100), so 0.19.1's "under 100 is an echo" dropped real presses; now only the exact colour
  last sent to that pad is taken as an echo. And its custom-mode pads arrive on the Launchkey's keys channel: CCs
  36-51 and the encoder CCs (21-28, 52-59) on KEYS CH (when set) are the controller's too (never notes), and bring
  this unit back to the Launchkey's screen like CTRL CH does. Test pad_echo.txt.
- 0.19.6 (found in KEE, 0.3.1): the note limit never held. At the limit, voice_start looked for the oldest voice
  among all of them, voices at rest included (at rest a voice keeps its released flag and age), so it took a free
  voice and the notes went past the processor's limit: likely why 0.15.3 showed LIMIT 3/4 with the meter still red.
  Now only sounding voices give way, a released one first (checked on the host with the cap forced to 2: 4 notes
  held gave 4 voices before, 2 now). A voice shed by the overload guard fades out over 3 ms (FADE_SUB sub-blocks)
  instead of dropping 12 dB at once. Host renders unchanged (the host has no limit).

## Strings and pads with characters of their own, 128 more presets (0.19.7)

Dan: many of the strings and pads sounded alike. Loom's 64 pads came over with one envelope, one reverb, one chorus
and Loom's single LFO, and none of Chapmania's later effects. `weft/tools/revoice.py` now gives each of them (and
`loom_presets.py` applies it) a character: its own envelope, reverb type (HALL, ROOM, CHAMBER, PLATE, CATHEDRAL,
CLOUD, BLOOM, DARK, INFINITE), chorus mode, and where it fits a phaser, tape, lo-fi, motion (tremolo, auto-pan,
pulse), a second LFO, the 0.18 tables (AIR, TUBE, HOLLOW, SPECTRA, SWEEP) or another filter (LP24, LADDER, NOTCH).
The string sounds are now distinct: PWM STRGS a string machine (ensemble and phaser), SLOW CELLO one cello in a
small room with a late vibrato, DEEP BOWED a low section, WAVERING a seasick flanged section, CHAMBER STRINGS (was PWM
STRINGS) a brighter section, TREMOLO STRINGS (was BOWED STRINGS) a bowed tremolo. 19 of Chapmania's own presets
changed too; the names that were used twice changed (ASH CHOIR, OCTAVE BLOOM, NEBULA, HALO PARTIALS, THUMB PIANO,
FROSTED BELL).

128 new factory sounds follow Chapmania 1-96, in 8 banks of 16 named on the screen: STRINGS, TEXTURES, KEYS 2,
BELLS 2, LEADS 2, ATMOSPHERES, PULSES (arps and gated sounds) and WEIRD. They are written in
`weft/tools/more_presets.py` (pv.py's short names), which writes `weft/more_presets.h`; each has at most 31 values.
All are on wavetables, mutators and the effects (no added engines). User slots now start at preset 352 (USER 1);
saved user sounds keep their slot, and all 64 slots stay.

Checked on the host (scratch tools outside the repository): every preset rendered with a 4-note chord, compared by
spectrum, envelope, movement, stereo width and noise. Among the 95 slow sustained sounds the pairs closer than the
earlier closest ones went from 16 to 4. Levels: the new sounds are set (AMP LEVEL) to the same loudness as the old
ones (single-voice leads and arps 6 dB under a chord). Processor: callgrind on the same chord, eng_render's
instructions: every new or changed preset is at or under 425 M (DREAM SAWS 409 M, SAW CATHEDRAL 498 M, the
heaviest before). Tests basic.txt and users.txt follow the new user numbering.

## A deeper FX bench: delay and reverb modes, three insert slots (0.19.9)

Dan asked whether any effects duplicated each other and how deep the FX bench could go. An audit (host renders, each
effect against the others) found one true duplicate: the delay's STEREO mode fed both sides the same mono sum, so it
sounded exactly like MONO. CATHEDRAL and DARK are close to HALL with SIZE, TONE and MOD turned, but about 30 presets
use them, so they stay as they are. (0.19.8 is left for the Launchkey work.)

- Delay: STEREO now takes each side's own input. New modes: REVERSE (each window of the delay time read backwards,
  two windows crossfaded, ping-ponged), TAPE (the read point wanders with a slow wow and a little flutter, repeats
  through a soft clip, darker) and DUB (ping-pong, repeats band-passed and soft-clipped; the feedback can pass 100%).
- Reverb: SPRING (short lines, strong wobble, bright and quick) and GATED (a dense 3 s tail cut once the playing
  stops for the hold time; SIZE sets the hold, 80-680 ms).
- Three insert slots on the FX pad's new pages FX SLOT 1-3, on the voices' sum before the FX bus, in series. Each has
  a TYPE, three knobs named by the type, and MIX. Types: LOW PASS and HIGH PASS (CUTOFF, RESO, SWEEP), AUTO-WAH (SENS,
  RESO, RANGE), DRIVE (DRIVE, TONE, ASYM), FOLD (FOLD, BIAS, TONE), RING MOD (FREQ, WOBBLE, SPREAD), FREQ SHIFT
  (SHIFT +-1000 Hz, FEEDBACK, SPREAD), COMPRESS (SQUEEZE, SPEED, GAIN), RESONATOR (PITCH, DECAY, CHORD: four tuned
  combs), SLICER (PATTERN 1-16, RATE 1/4-1/32 at the tempo, SMOOTH; MIX is its depth) and DOUBLER (TIME, DETUNE,
  SPREAD). RESONATOR and DOUBLER share one buffer: only the first slot using either runs it. Turning TYPE sets the
  knobs to that type's starting point.
- The slots live in the 27 values the drum kit had (removed in 0.17): 15 for the slots, 12 spare. Saves from before
  0.19.9 still hold drum values there, so they are reset as they load: the current sound (WFS2 record, rsv2 = 1 now
  marks the new meaning) and the user slots (objects now "WFU3"; a "WFU2" object is converted as it is read).
  Checked on the host with a flash image saved by 0.19.7 with drum values set.

Every existing preset renders bit-identical to 0.19.7 on the host (all delay and reverb modes they use, Loom and
Chapmania presets sampled). Processor (callgrind, one note, instructions a sample over the 1169 base): the slots cost
SLICER +79, COMPRESS +109, RING MOD +110, LOW/HIGH PASS +135-149, DOUBLER +140, FOLD +158, AUTO-WAH +167, DRIVE +208,
RESONATOR +312, FREQ SHIFT +440 (+490 with feedback); delay REVERSE +78, TAPE +116, DUB +90 (PING +58); SPRING
as HALL, GATED +16. All cost nothing while off. Image 564.9 KB of ~581.5 KB; RAM .data+.bss 83.4 of 96 KB (the
slots' shared 8 KB buffer). Test weft/tests/fx_slots.txt.

## Near-duplicates replaced, 40 sounds on the new effects, favourites (0.21)

(0.20 was the build Dan turned down; this follows 0.19.9.)

Dan: many presets sounded alike. Every one of the 352 factory presets was rendered with the same chord and compared
two ways at once: by sound (spectrum in six bands, brightness, attack, sustain, tail, movement, tremolo, width,
noise) and by settings (tables, mixer, filter, envelopes, effects). The pairs close on both were taken one at a
time, the more crowded of each pair going, 40 in all (the EP family, mallets, church bells, pipes and organs were
the thickest clusters). In their places are 40 new sounds built on 0.19.9's effects: insert slots (RESONATOR,
SLICER, FREQ SHIFT, DOUBLER, AUTO-WAH, DRIVE, FOLD, RING MOD, COMPRESS, filters), REVERSE / TAPE / DUB / STEREO
delays and SPRING / GATED reverbs, each in keeping with its bank. They are written in `weft/tools/new_presets.py`
(NEW, keyed by preset number): `loom_presets.py` takes Loom's places, `more_presets.py` and `weft/new_presets.h`
(NEWP_<number>, used in FACTORY's rows) the others. Every preset keeps its number, so program changes, the saved
sound and the user slots are untouched. With the same measure, the pairs under the closeness mark went from 273 to
205. Levels matched to each bank (AMP LEVEL); processor: every new sound at or under DREAM SAWS (413 M, callgrind,
4-note chord).

Favourites: SAVE + PLAY marks the current preset as a favourite (again: the mark comes off); SAVE + SEQ turns
FAVOURITES ONLY on or off, and then PRESET (the knob or the Launchkey's encoder) steps through the marked presets
alone. A favourite shows a small square before its name in the header and FAV after its bank when chosen. Kept in
a new store object OBJ_FAVS (0xCE000, "WFF1": a bit per preset number, user slots included). Tests favs.txt.
