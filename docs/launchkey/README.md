# Launchkey Mini MK4 custom mode for the FM1 module workflow

This is the shared MIDI map between the Launchkey Mini MK4 and the module-workflow firmware.
The firmware and the Components custom modes must both follow it. The same map is in
[module-map.json](module-map.json) for code.

Wiring: Launchkey TRS MIDI out to FM1 TRS MIDI in. The pads keep fixed colours in this setup.

## The map

| What | MIDI channel | Message |
|---|---|---|
| Keys, pitch strip, mod strip | 1 (the Launchkey's normal channel) | notes, pitch bend, CC 1 |
| 16 pads (module buttons) | 15 | notes 36 to 51, momentary |
| 8 encoders (follow the page) | 15 | CC 21 to 28, relative if Components offers it |

Channel 15 keeps the module controls apart from the keys, and away from Loom's channel 16 panel map.

### Pads

Momentary: note on when pressed, note off when released. The firmware needs the release for
"hold a pad and press another" (mod assign).

| Top row | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Module | OSC 1 | OSC 2 | OSC 3 + noise | MUTATE | MIXER | FILTER | AMP | ARP |
| Note | 36 (C1) | 37 (C#1) | 38 (D1) | 39 (D#1) | 40 (E1) | 41 (F1) | 42 (F#1) | 43 (G1) |
| Colour | blue | blue | blue | purple | purple | orange | orange | teal |

| Bottom row | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Module | ENV | LFO | MATRIX | MACROS | FX | VOICE | PAGE < | PAGE > |
| Note | 44 (G#1) | 45 (A1) | 46 (A#1) | 47 (B1) | 48 (C2) | 49 (C#2) | 50 (D2) | 51 (D#2) |
| Colour | green | green | yellow | yellow | teal | purple | white | white |

Note names use C3 = 60 (Novation and Ableton naming). If Components shows C4 = 60, each name is one
octave higher (36 = C2). The number is what matters.

Tapping a pad again steps through that module (ENV 1 > 2 > 3 > 4, LFO 1 > 4, FILTER 1 > 2,
MUTATE 1 > 2, MATRIX slots 1-8 > 9-16, FX pre > delay > reverb). That is done in the firmware, not the
Launchkey.

### Encoders

CC 21 to 28 on channel 15, encoder 1 on the left.

- Preferred: relative. 64 means no movement, 65 and up is clockwise by (value - 64), 63 and below is
  anticlockwise by (64 - value).
- Fallback: absolute, 0 to 127. The firmware uses the change from the last value it received on that CC, so
  values never jump when the page changes. The catch: an absolute encoder stops at 0 and 127, so after many
  page changes a knob can run out of travel in one direction. Turn it back the other way to recover travel.
- Encoder bank 2 is unused for now. CCs 29 to 36 on channel 15 are reserved for it.

### Pad colours

The Components "Off Colour" is the resting colour, so set it to the group colour. Set "On Colour" to white so
a press flashes.

| Group | Colour | Palette index, bright | Palette index, dim |
|---|---|---|---|
| Oscillators | blue | 45 | 47 |
| Shaping and voice (MUTATE, MIXER, VOICE) | purple | 49 | 51 |
| Filter and amp | orange | 9 | 11 |
| Modulators (ENV, LFO) | green | 21 | 23 |
| Matrix and macros | yellow | 13 | 15 |
| FX and arp | teal | 33 | 35 |
| Page buttons | white / grey | 3 | 1 |

The indices are from Novation's standard 128-colour palette and are for the firmware's optional pad feedback
(note on channel 15, same note number, velocity = palette index). Feedback only reaches the pads through a
computer or USB MIDI host box, and it is not yet tested whether custom-mode pads accept it.

## Making the custom modes in Components

Novation does not publish the file format for MK4 custom modes, so there is no ready-made file to import yet.
Building them by hand takes about ten minutes. Once built, export them from Components and they can be kept in
this folder for next time.

The Launchkey Mini MK4 keeps pad modes and encoder modes separately, so this is two custom modes.

1. Open Components: the desktop app, or components.novationmusic.com in Chrome or Edge. Connect the Launchkey
   by USB. The indicator top right should turn green.
2. Choose the Launchkey Mini MK4, then Custom Modes.

### Pad custom mode "FM1 Modules"

3. New custom mode, type Pads. Name it FM1 Modules.
4. For each of the 16 pads, from the tables above:
   - Message type: Note
   - Note: the number from the table
   - Channel: 15
   - Behaviour: Momentary
   - Off Colour: the group colour. On Colour: white.
   - Velocity or On value: leave as it is. The firmware ignores it.
5. Send it to the Launchkey, into pad Custom slot 1.

### Encoder custom mode "FM1 Encoders"

6. New custom mode, type Encoders. Name it FM1 Encoders.
7. Bank 1, encoders 1 to 8:
   - Message type: CC
   - CC: 21, 22, 23, 24, 25, 26, 27, 28
   - Channel: 15
   - Resolution: 7 bit
   - Mode: Relative if Components offers it. If not, leave it absolute with minimum 0 and maximum 127.
8. Bank 2: leave every encoder Off.
9. Send it to the Launchkey, into encoder Custom slot 1.

### Using it

10. On the Launchkey: hold Shift and press the pad labelled Custom 1 in the pad mode row (bottom right group)
    to pick FM1 Modules, and the Custom 1 pad in the encoder mode row (top right group) to pick FM1 Encoders.
    Sending from Components also selects the mode straight away.
11. Check that the keys are on channel 1, or whatever channel the FM1 firmware listens to for notes.
12. Export both custom modes from Components and keep the files. Factory reset on the Launchkey wipes them.

### Testing before the firmware exists

Plug the Launchkey into a computer by USB and open [tester.html](tester.html) in Chrome or Edge (download it,
then open the file). It listens to the Launchkey over Web MIDI and lights each pad and encoder on screen as you
press and turn it, so you can see the map is right. Each pad should show its note on channel 15, and each
encoder CC 21 to 28 on channel 15. With relative mode, slow clockwise turns show 65 and anticlockwise 63.
