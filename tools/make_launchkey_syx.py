#!/usr/bin/env python3
"""Build the FM1 Modules pad custom mode (.syx) for the Launchkey Mini MK4 from
docs/launchkey/module-map.json. The record layout is copied from Components exports;
see docs/launchkey/syx-format.md for what is known and what is guessed."""
import json, pathlib, sys

HERE = pathlib.Path(__file__).resolve().parent.parent / "docs" / "launchkey"
HEADER = bytes.fromhex("F0 00 20 29 02 13 05 00 45")
MID = bytes.fromhex("7F 00 1A 01 1A 04 40 07 00 20")

def custom_mode(kind, name, records, controls):
    name = name.encode("ascii")
    out = HEADER + bytes([kind]) + MID + bytes([len(name)]) + name
    for r in records:
        out += r
    for c in controls:
        out += bytes([0x60, c])
    return out + b"\xF7"

def pads(m, flags):
    ch = m["controls_channel"] - 1
    recs, ctls = [], []
    for p in m["pads"]["map"]:
        ctl = (0 if p["row"] == "top" else 8) + p["col"] - 1
        colour = m["groups"][p["group"]]["on_index"]
        # 49 ctl 02 colour 00 channel flags 00 cc 7F 00 (02 = CC message). The flags byte is 40 in the default
        # export. 40 and 00 both gave channel 15 on Dan's Launchkey, so 40 is kept.
        recs.append((ctl, bytes([0x49, ctl, 0x02, colour, 0x00, ch, flags, 0x00, p["cc"], 0x7F, 0x00])))
        ctls.append(ctl)
    recs.sort()
    return custom_mode(0x01, "FM1 Modules", [r for _, r in recs], sorted(ctls))

if __name__ == "__main__":
    m = json.loads((HERE / "module-map.json").read_text())
    for flags, fname in ((0x40, "FM1-Modules.syx"),):
        data = pads(m, flags)
        assert all(b < 0x80 for b in data[1:-1])
        (HERE / fname).write_bytes(data)
        print(fname, len(data), "bytes")
