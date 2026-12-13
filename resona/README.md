# KRISTAEMILEELIZABETH

A physical-modelling synth for the M-VAVE FM-1, on fm1-base, written for Dan's second unit (FM1-B). It sits beside
Chapmania (FM1-A, wavetable pads): struck, bowed and plucked objects, in the spirit of resonator instruments such as
Chromaphone and Rings, but its own design. The folder is `resona/` (the working name); the firmware, its screens and
its files are called kristaemileelizabeth.

## The sound

- **Exciter**: a mallet strike (hardness, contact noise, velocity to hardness), a bow (noise with colour and swell)
  and dust (random tiny hits).
- **Object A**: a modal resonator, up to 24 modes, 16 models: BAR, MARIMBA, XYLO, BELL, BOWL, GLASS, PLATE, DRUM,
  TINE, REED, KALIMBA, STRING, TUBE, GONG, CHIME, HARMONIC. Decay, material (how fast the high modes die), inharmonic
  stretch, strike position, brightness, mode count, beating pairs, pickup (TINE and REED: the electric piano's
  pickup curve).
- **Object B**: a waveguide (STRING, TUBE, BUZZ) with decay, damping, pickup position and character.
- **Coupling**: parallel, A into B or B into A, with feedback, mute on release, the exciter heard directly.
- **Sympathetic strings**: four strings tuned to a chord over the newest note (or the scale's root), rung by the sound.
- Then the filter, amp, envelopes, LFOs, mod matrix, macros, arpeggiator, MPE, scale and the FX rack from Chapmania.

64 presets in four banks: MALLETS, BELLS, KEYS (modelled tine and reed electric pianos among them), PADS, then a
DRUMS bank of 8 (0.3).

**Drum kits** (DRUMS page: EXCITER pad twice): KIT STUDIO, LOFI or HAND makes each key a drum by its place in the
octave (C kick, C# rim, D snare, D# clap, E/F/G toms, F# closed hat, G# open hat, A crash, A# ride, B cowbell; the
hand kit: congas, bongos, tabla na/tin/ge, frame drum and tek, udu, shaker). A drum is a strike into its own modal
body plus a layer of swept tone and filtered noise bursts; a closed hat chokes the open one. TUNE, DECAY, SNAP (the
noise), TONE and CRUNCH (drive and fewer levels) act on the kit. KIT OFF plays the sound as usual.

## Pages and controller

The same module layout as Chapmania, so the hands find the same places. Launchkey Mini MK4 pads (CC 36..51) and
encoders (bank 1 CC 21..28, bank 2 CC 52..59), all relative, on **channel 16**; keys on **channel 2** (MIDI page:
VOICE pad five times; set KEYS CH to OMNI to play from any channel). Custom modes: `launchkey/FM1B-Modules-ch16.syx`,
`launchkey/FM1B-Encoders-ch16.syx` (built by `tools/make_launchkey_syx.py`).

Pads: EXCITER, OBJ A (twice: OBJECT A 2), OBJ B, COUPLE (twice: SYMPATHY), MIXER, FILTER, AMP, ARP / ENV, LFO,
MATRIX, MACROS, FX, VOICE, PAGE <, PAGE >.

## Look

A garden at dusk: a plum ground, flower colours for the modules, rounded tags and boxes, a vine under the header, a
flower bud at the tip of each value, every word in lower case (fm1.toml font_full gives M and L lower case). The intro
grows a hill, stems and flowers, a butterfly, then drops the name in a letter at a time.

## Lights

The pads and keys run a light show (MARQUEE) while it starts up, then settle: pads in their modules' colours, the
shown module's pad white, keys glowing, every sounding note's key bright (keys, arpeggiator, MIDI). LIGHTS page (VOICE
pad three times): LIGHTS picks a show to keep running (OFF, CHASE, MARQUEE, SLOTS, JACKPOT, RAINBOW, SPARKLE, PULSE),
LT SPEED its pace, KEY LIGHTS how the keys light (NOTES ONLY, ALWAYS LIT, LIT + SHOW). Its picture shows the pads as
lit now. The MIDI page is VOICE five times.

## CPU

Modes run four at a time, coefficients are cached per voice, quiet modes are skipped, and every other voice renders on
the second core (falls back to one core). The adaptive note limit from Chapmania stays. Host cost (callgrind, x86
instructions per voice-sample): about 440 for the heaviest presets, so four voices fit on two cores with room.

## Build and test

```
python3 fm1-base/tools/build.py resona            # build/kristaemileelizabeth.fwsc
python3 fm1-base/tools/build.py resona --host     # host simulator
resona/build/host/kristaemileelizabeth_host resona/tests/basic.txt resona/build/host
resona/build/host/kristaemileelizabeth_host resona/tests/presets.txt resona/build/host   # all 64, wavs p00..p63
python3 fm1-base/tools/build.py resona --web      # browser emulator (emsdk)
```

Settings live at 0xB0000..0xBBFFF, apart from Loom's and Chapmania's, so moving between the three keeps all of them.

## MIDI clock

Incoming MIDI clock (any port; 24 ticks a beat) sets the tempo of the arp and the tempo-synced delay, and the ARP page
shows it. About 500 ms after the last tick the unit goes back to its own TEMPO setting. Start and stop still turn the
arp on and off. The arp's steps follow the clock's tempo, not its exact tick positions. Test: `tests/clock.txt`.

## One Launchkey for both FM-1s (0.4)

The Launchkey's keys (and chords) can stay on one channel for both units: set KEYS CH to 1 on the MIDI page here
(Chapmania's is 1). Whichever unit's pads were pressed last has the keys, the encoders, the Launchkey's screen and
its pad lights. This unit's pads are now CC 102-117 (`launchkey/FM1B-Modules-ch16.syx`, made by
`tools/make_launchkey_syx.py`; import it again into pad Custom 2); Chapmania's are CC 36-51, so the two pad modes
differ even when the Launchkey's pads follow its keys' channel. CC or notes 36-51 on CONTROL CH (the old pad mode)
still work as this unit's pads. The first press of one of our pads while FM1-A has the Launchkey only takes it back
(the page stays, the screen says "keys here"). The unit without the keys ignores note-ons, bend, wheel, pressure and
program changes but still lets go of notes it is playing; MPE member channels still play. Either unit's encoder mode
(channel 15 or 16) turns the unit that has the Launchkey. Switching: Shift + 14 (pad Custom 2), let go of Shift, tap
14 again. Test `tests/basic.txt` (updated).
