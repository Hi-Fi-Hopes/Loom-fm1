# Loom

A wavetable groovebox firmware for the 1st Gen M-VAVE FM-1, built on [fm1-base](https://github.com/charlesvestal/fm1-base).
Serum-style voices with sloop-style song building.

**Status: test build 0.1.** It runs in fm1-base's host simulator and browser emulator. It has **not** been built for
or run on a real FM-1 yet. Don't flash it.

## What's in 0.1

- **Synth track**, 6 voices: two wavetable oscillators (6 tables of 8 frames, band-limited), each with a position and a
  warp (sync, bend, PWM, mirror, FM from the other oscillator); a sub, noise and drive; a low/band/high-pass filter
  with resonance and an envelope; amp and filter envelopes; glide; one LFO (sine, triangle, saw, square, S+H) onto
  wavetable position, cutoff or pitch.
- **Four synth drums**: kick, snare, hat, metallic perc, each with tune, decay, tone and level.
- **Sequencer**: 8 patterns of up to 16 steps over 5 tracks, step entry and live recording, two parameter locks per
  step, swing, mutes, pattern copy, and a song of up to 16 slots (pattern and repeats).
- **16 presets** for the synth: a factory set (basses, leads, pads, keys, plucks, FX) that you can save over.
- **Live visuals** (EDIT to cycle, or leave them off): an ambient full-screen trace that reacts to the drums, an oscilloscope, spectrum bars, pop-ups of the value you turn, wavetable ghosts as the position moves, and a song map while the song plays.
- A demo song on first start.

Not yet: unison, the 8-slot mod matrix, the mod-assign button, effects, per-section mutes, and importing wavetables.

## Controls

| Control | Job |
| --- | --- |
| Keys | Play the synth; with a drum track picked, the first four white keys play the drums |
| SEQ | Step mode: white keys are steps 1-16, black keys 1-5 pick the track. Hold a step: SELECT changes its note, the knobs lock values to it |
| SEL | Next track. Hold SEL + black keys 1-5: jump to that track. Hold SEL + white keys 1-5: mute tracks |
| PLAY / REC | Start and stop / record what's played while playing |
| SELECT | Page |
| EDIT | Visuals: ambient (full screen), oscilloscope, spectrum, then off. Any page button leaves them |
| HOME, FX, ENV, LFO | Jump to the oscillators, filter, envelopes, LFO |
| ALGO | Filter cutoff, always |
| PRESET | Pattern (switches at the end of the bar while playing) |
| K1-K4 | The page's four values |
| GLO | Song mode |
| ARP | Copy the pattern to the next |
| SAVE | Tap: save everything. Hold SAVE + white key 1-16: store the synth sound in that preset slot |
| SEL + PRESET | Browse the presets (hold SEL, turn PRESET) |
| OCT- / OCT+ | Octave |

## Weft (in weft/)

A second firmware in this repository: a module-page synth built from Loom's sound. Pads on a controller (a Launchkey
Mini MK4) pick a module, its eight encoders turn that module's eight values. See [weft/README.md](weft/README.md).

## Building

    git clone --recursive https://github.com/Hi-Fi-Hopes/loom-fm1
    cd loom-fm1
    python3 fm1-base/tools/build.py . --host      # the simulator: build/host/loom_host
    build/host/loom_host tests/basic.txt build/host
    python3 fm1-base/tools/build.py . --web       # the browser emulator (needs emcc): build/emu
    python3 tools/gen_tables.py wavetables.h      # only after changing the wavetables

A firmware build for the FM-1 needs JieLi's toolchain (see fm1-base's README). Before flashing anything, back up the
whole flash with [M-Flasher](https://github.com/jvitkauskas/m-flasher).

## Licence

MPL-2.0. fm1-base and felucca-bsp are MPL-2.0 too.
