# Launchkey Mini MK4 custom mode .syx (Components export), notes so far

Worked out from one export (FM1-Encoders.syx, made by hand in Components). Not documented by Novation.

```
F0 00 20 29 02 13          Novation header, Mini MK4 family
05 00 45 00 7F 00 1A 01 1A 04 40 07 00 20 0C   meaning not known yet (slot, mode type, version?)
<name, ASCII>              "FM1 Encoders"
16 x control record, 11 bytes each:
  49 <ctl> 02 00 00 <ch> <flags> 00 <cc> 7F 00
    ctl   38-3F = bank 1 encoders 1-8, 68-6F = bank 2 encoders 1-8
    ch    MIDI channel minus 1 (0E = channel 15)
    flags 02 on bank 1, 40 on bank 2 (meaning not confirmed; possibly encoder mode)
    cc    CC number
    7F    probably the maximum value (minimum 00 before it?)
16 x "60 <ctl>"            one per control, meaning not known
F7
```

In this export bank 1 is CC 21-28 on channel 15 (matches the map). Bank 2 is CC 29-36 on channel 2.
