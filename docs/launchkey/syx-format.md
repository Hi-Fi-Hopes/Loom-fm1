# Launchkey Mini MK4 custom mode .syx (Components export), notes so far

Worked out from two of Dan's exports: FM1-Encoders.syx (made by hand) and a default pad mode.
Not documented by Novation. "Guess" means not yet confirmed by an export.

```
F0 00 20 29 02 13          Novation header, Mini MK4 family
05 00 45                   fixed in both exports
<kind>                     00 = encoder mode, 01 = pad mode
7F 00 1A 01 1A 04 40 07 00 20   fixed in both exports
<len> <name, ASCII>        name length, then the name
16 x control record, 11 bytes:
  49 <ctl> 02 <col> 00 <ch> <flags> 00 <num> 7F 00
    ctl    encoders: 38-3F bank 1, 68-6F bank 2. pads: 00-07 top row, 08-0F bottom row
    col    pads: colour, Novation palette index (guess: Off colour). 00 for encoders
    ch     MIDI channel minus 1 (0E = channel 15)
    flags  Dan's relative ch 15 encoders: 02. Defaults (encoders and pads): 40. Guess: bit 02 = relative,
           40 = Global channel or the default behaviour. Unconfirmed
    num    CC number (encoders) or note number (pads)
    7F     probably the maximum or On value
16 x "60 <ctl>"            one per control. Guess: control label, empty here
F7
```

`tools/make_launchkey_syx.py` builds FM1-Modules.syx (flags 40, as in the default export) and
FM1-Modules-alt.syx (flags 00) from module-map.json. Whichever one makes the pads send notes on
channel 15, momentary, in tester.html is the right one; then delete the other.
