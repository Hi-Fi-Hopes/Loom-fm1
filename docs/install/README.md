# Phone and tablet installer

`index.html` installs loom-fm1 firmwares (Chapmania, KEE, Loom) from Android Chrome or the iOS MIDIWeb Browser app,
over USB MIDI, into m-bootloader's MIDI mode or a running loom-fm1 firmware. `fm1ota.js`, `fm1pkg.js` and
`fm1ports.js` are copied unchanged from fm1-base `web/` (commit 30397702, MPL-2.0).

To publish a new build: copy the `.fwsc` into `builds/` and update `builds/builds.json`.
