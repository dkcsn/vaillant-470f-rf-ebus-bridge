# Passive eBUS adapter prototype

The hardware reference is the [xyzroe eBus-TTL adapter](https://github.com/xyzroe/eBus-TTL-adapter/tree/876c11d5d76e745481a38607c202d68f85f22fdc). The reference folder contains the upstream schematic, iBOM, Gerbers and hardware license. The silkscreen, schematic and Gerber revision labels differ. Match connectors by pin and net before assembly.

| X2 pin | Bench wiring |
|---|---|
| 1 | Logic-side GND |
| 2 | RX, pulled up to 5 V. Use a 5 V tolerant non-inverting buffer powered at 3.3 V, such as SN74LVC1G17, before the ESP input. |
| 3 | TX. Leave the contact and wire physically disconnected. |
| 4 | Independent regulated 5 V logic supply |

Two optocouplers separate the bus and logic domains on the schematic. Isolation voltage and board clearance have not been independently tested. Provide 100 nF decoupling at the buffer. Keep bus and logic grounds separate, including through test equipment.

## Assembly files

Run `python3 prepare.py` followed by `python3 jlc_quote.py` from this folder to rebuild the production files. The 15.2 × 42.7 mm PCB archive contains the board outline, copper, mask, silkscreen, top paste and plated drill files. BOM and placements derive from iBOM. Review orientations and polarity in the manufacturer's placement preview and decide whether to fit the through-hole connectors by hand. The buffer, cable and ESP development board are external. These files are prototype manufacturing inputs and have not been validated on an assembled board.

## Bench validation

First use an isolated, current-limited simulator, separate logic power and a known 2400 baud 8N1 stream. Check logic levels and framing, including during reset. Copy `rxbridge/settings.h.example` to `rxbridge/settings.h`, choose pins for the actual board and keep TX physically open. The sketch forwards raw received bytes to one TCP client. Verify the stream byte for byte before considering a boiler connection. The installed Vaillant ecoTEC plus model was VC DK 156/5-5 R4. Only the wireless receiver has been tested on this installation.

For local ebusd monitoring use read-only mode with polling disabled and a local configuration directory. The [esp-ebus hardware](https://github.com/esp-ebus/ebus-adapter-hardware) and [john30 adapter firmware](https://github.com/john30/ebusd-esp32) use distinct board profiles. Their firmware compatibility with an arbitrary C3 board plus xyzroe adapter is unverified.
