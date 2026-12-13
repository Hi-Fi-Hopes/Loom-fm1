#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Writes kristaemileelizabeth's two Launchkey Mini MK4 custom modes (Novation Components imports .syx): the pads
and the encoders on MIDI channel 16, so FM1-B answers them while Chapmania on FM1-A keeps channel 15. Same layout as
Chapmania's, except that the pads send CC 102-117 (0.4: Chapmania's send CC 36-51, so the two units' pad modes differ
even when the Launchkey's pads follow its keys' channel; the unit whose pads were pressed last has the keys). Encoders
bank 1 CC 21-28 relative, bank 2 CC 52-59 relative; the format is worked out from Components' own exports
(hydra-workflow/launchkey/syx-format.md).

    python3 resona/tools/make_launchkey_syx.py OUTDIR
"""
import sys, pathlib

HEAD = [0xF0, 0x00, 0x20, 0x29, 0x02, 0x13]        # Novation, Launchkey Mini MK4
CH = 16 - 1
# the pads, top row then bottom row, and their colours (Launchkey palette: as FAM_PAD in app.c, bright)
PADS = [("EXCITER", 57), ("OBJ A", 57), ("OBJ B", 57), ("COUPLE", 53), ("MIXER", 53), ("FILTER", 9), ("AMP", 9),
        ("ARP", 37), ("ENV", 17), ("LFO", 17), ("MATRIX", 13), ("MACROS", 13), ("FX", 37), ("VOICE", 53),
        ("PAGE <", 3), ("PAGE >", 3)]


def mode(kind, name, records):
    out = HEAD + [0x05, 0x00, 0x45, kind, 0x7F, 0x00, 0x1A, 0x01, 0x1A, 0x04, 0x40, 0x07, 0x00, 0x20, len(name)]
    out += list(name.encode("ascii"))
    for r in records:
        out += r
    for r in records:
        out += [0x60, r[1]]
    out.append(0xF7)
    assert all(b < 0x80 for b in out[1:-1]), "SysEx data bytes are 7-bit"
    return bytes(out)


def main(d):
    d = pathlib.Path(d)
    pads = [[0x49, i, 0x02, col, 0x00, CH, 0x40, 0x00, 102 + i, 0x7F, 0x00] for i, (_, col) in enumerate(PADS)]
    (d / "FM1B-Modules-ch16.syx").write_bytes(mode(1, "FM1B Modules", pads))
    enc = [[0x49, 0x38 + i, 0x02, 0x00, 0x00, CH, 0x02, 0x00, 21 + i, 0x7F, 0x00] for i in range(8)]
    enc += [[0x49, 0x68 + i, 0x02, 0x00, 0x00, CH, 0x02, 0x00, 52 + i, 0x7F, 0x00] for i in range(8)]
    (d / "FM1B-Encoders-ch16.syx").write_bytes(mode(0, "FM1B Encoders", enc))


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else ".")
