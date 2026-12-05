# Launchkey Mini MK4 custom mode .syx (Components export), notes so far

FM1-Encoders.syx now has bank 2 set to CC 52-59, ch 0E, flags 02 (edited from Dan's export).
Worked out from two of Dan's exports: FM1-Encoders.syx (made by hand) and a default pad mode.
Not documented by Novation. "Guess" means not yet confirmed by an export.

```
F0 00 20 29 02 13          Novation header, Mini MK4 family
05 00 45                   fixed in both exports
<kind>                     00 = encoder mode, 01 = pad mode
7F 00 1A 01 1A 04 40 07 00 20   fixed in both exports
<len> <name, ASCII>        name length, then the name
16 x control record, 11 bytes:
  49 <ctl> <type> <col> 00 <ch> <flags> 00 <num> 7F 00
    type   02 = CC (confirmed: Dan's pads from this file show as CC). Note code not known yet
    ctl    encoders: 38-3F bank 1, 68-6F bank 2. pads: 00-07 top row, 08-0F bottom row
    col    pads: colour, Novation palette index (guess: Off colour). 00 for encoders
    ch     MIDI channel minus 1 (0E = channel 15)
    flags  Dan's relative ch 15 encoders: 02. Defaults (encoders and pads): 40. Guess: bit 02 = relative,
           40 = Global channel or the default behaviour. Unconfirmed
    num    CC number
    7F     probably the maximum or On value
16 x "60 <ctl>"            one per control. Guess: control label, empty here
F7
```

Flags 40 and 00 both gave channel 15 and momentary 127/0 on Dan's Launchkey, so the flags byte is not the
channel switch. `tools/make_launchkey_syx.py` builds FM1-Modules.syx (flags 40) from module-map.json.
