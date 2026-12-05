# CalorBridge 470f firmware

This is the first passive receiver firmware for an ESP8266 D1 mini-compatible
board with the same CC1101 wiring used by `multical21-reader-firmware`.

## Firmware versions

The validated installed receive-only version is **0.4.10**. It supports directed register
replies, automatic display identity suggestions, local HTTP and authenticated
OTA. The separate **0.5.8 active-read build** is the permanent, bounded RF
read mode. It cannot send arbitrary payloads: it exposes only the five reviewed
read probes and requires a device-local active-read password. Replace `PORT` in
the USB example with the serial port from `pio device list`.

Earlier milestones

- `0.1.0`: live-validated working baseline;
- `0.2.0`: P0/P1 receive-path candidate;
- `0.2.1`: decoder correction and passive packet-history candidate.
- `0.2.3`: Wi-Fi reconnect diagnostics;
- `0.3.0`: generic `B5 16` group capture and documented `16/01` decoding.

The running version is visible on the hardware page and in
`/diagnostics.json`. See `../CHANGELOG.md` for the exact change history.

## Safety boundary

- RF receive only: there is no `STX` command or transmit API in the driver.
- `PATABLE` is forced to zero at every radio initialization.
- the CC1101 driver accepts only an explicit RX-safe strobe allowlist;
- The radio watchdog reports and resets any unexpected TX state.
- No eBUS wiring is used by this build.
- Wi-Fi credentials and the installation identity are stored only in the
  device EEPROM and are not present in the repository or binary defaults.

The active-read build uses the same CC1101 module in half-duplex mode. Its local
Setup page and serial console can start only `TX READ5`; no HTTP or serial input
can supply a payload, register, target address or identity. The final hardware
adds a `TX_ARM` jumper between D1/GPIO5 and GND. See the repository's [active
protocol plan](../docs/ACTIVE_PROTOCOL_PLAN.md).

### Per-module frequency calibration

Different CC1101 modules can have a small crystal-frequency error. **RF
frequency calibration** in the active build's Setup page stores a local signed
`FSCTRL0.FREQOFF` offset for the installed module; the default remains zero.
One step is approximately 1.587 kHz and the allowed range is -120 to +120.
This changes the shared frequency synthesizer, therefore it tunes both RX and
TX. Calibrate only against a measurement receiver and keep the value local to
that hardware. The effective offset and register byte are available from
`/diagnostics.json`.

## Wiring

![D1 mini and CC1101 signal connections](../docs/images/d1-mini-cc1101-wiring.svg)

The drawing follows the component side of the [LaskaKit 868 MHz module](https://www.laskakit.cz/en/cc1101-bezdratovy-modul-868mhz-s-antenou/). With the antenna pads on the right, the left edge reads VCC, GND, MOSI, SCLK, MISO, GDO2, GDO0, CSn from top to bottom. The right edge reads GND, ANT, GND.

| CC1101 | ESP8266 D1 mini |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| CSN | D8 / GPIO15 |
| MOSI | D7 / GPIO13 |
| MISO | D6 / GPIO12 |
| SCK | D5 / GPIO14 |
| GDO0 | D2 / GPIO4 |
| GDO2 | Not connected |

## Live-validated CC1101 profile

The initial calculated profile did not detect the repeated 32-bit sync word.
Comparison with the stored HackRF captures showed a measured symbol rate of
approximately 38.593 kbaud and a carrier around 12-17 kHz above the nominal
868.275 MHz reference. The live-validated ESP8266 profile therefore uses:

| Parameter | Value |
| --- | --- |
| Center frequency | approximately 868.290 MHz |
| Data rate | approximately 38.593 kbaud |
| RX bandwidth | approximately 203 kHz |
| Modulation | 2-GFSK |
| Deviation | approximately 20.6 kHz |
| Repeated sync | `D3 91 D3 91`, 30/32-bit detection |
| Whitening | CC1101 PN9 |
| Packet mode | variable length with hardware CRC |

The first live validation received eight CRC-valid frames with zero CRC
failures. A later controlled comparison showed that the compact `16/05` family
does not track the displayed outside temperature. It is now retained only as a
unitless diagnostic candidate. Installation identity values are deliberately
omitted from this public documentation.

Version 0.2.x and later use GDO0 as a CRC-valid packet-ready interrupt, enable CC1101
CRC autoflush, and leave the radio continuously in RX after a valid frame.
Raw frames are copied into a fixed eight-entry queue before decoding, HTTP, or
MQTT work. This prevents network handling from extending the critical FIFO
service path.

## First boot

With no saved Wi-Fi configuration the device creates the open setup network
`calorbridge-470f-setup`. Open `http://192.168.4.1/setup` and enter Wi-Fi and,
optionally, MQTT settings. The RF identity filter is disabled by default so the
receiver can observe CRC-valid identities before one is selected.

Wi-Fi association and network scanning are non-blocking in version 0.2.x so
the RF FIFO continues to be serviced during onboarding.

The most recent 24 passive packets are available locally at
`GET /api/v1/rf-packets`. This endpoint is diagnostic and may contain local RF
identifiers, so captures must be sanitized before publication.

## Third-party HTTP integration

`GET /api/v1/integration` exposes the same non-sensitive field states used for
MQTT in a stable JSON envelope. Its `revision` advances only after the
receiver accepts a decoded RF field update. Poll it once without arguments,
then repeat with `?since=<revision>`; unchanged state returns `204 No Content`.
The response has `Cache-Control: no-store`, so browser and proxy caches cannot
hide a new RF update.

Version 0.3.0 also exposes `GET /api/v1/b516`. It retains every observed
`B5 16` selector and complete data payload, including unknown groups, together
with occurrence counts and changed byte offsets. Unknown selectors are not
presented as temperatures or settings.

## Build and upload

### Wi-Fi updates

Install a firmware with update support over USB once. On the connected LAN, open **Hardware → Update firmware over Wi-Fi**, sign in as `admin`, select the CalorBridge ESP8266 `firmware.bin` and install. The receiver restarts after a successful transfer. Read the new version from the top bar or `/diagnostics.json`. The diagnostics include actual flash capacity and free sketch space.

Each receiver generates its own password and keeps it across reboots and sketch updates. To retrieve it locally, open the USB serial monitor at 115200 baud and send the single character `?` while the device is connected to Wi-Fi. Keep the password in a private local store. ArduinoOTA also listens on port 8266. Browser uploads use the existing HTTP connection and need no inbound connection to the computer.

### USB build

```sh
pio run -d firmware
pio run -d firmware -t upload --upload-port PORT
```

### Controlled RF read experiment

Build and upload only while physically present at the installation:

```sh
pio run -d firmware -e esp8266_d1_mini_active_read5 -t upload --upload-port PORT
pio device monitor -p PORT -b 115200
```

In **Setup**, configure an active-read password, then enter it under **Run five
controlled reads**. Alternatively, issue `TX READ5` at the serial prompt. The
sequence first emits the two observed `B5 16` transport announcements (`08` and
`0C`), then emits three copies of each fixed `B5 09/29` request at a conservative
550 ms interval and returns the CC1101 to RX after every frame. It never accepts
a register, identity or payload from the command line. The probes are room-
temperature correction (`57/00`), LCD contrast (`5A/00`), heating-circuit names
1 and 2 (`3F/00`, `3F/08`) and language variant (`16/00`).

The spacing, repetition count and message order are derived from a recorded
470f startup. An RF reply is recorded as `read5_reply`, but an absent RF reply
is reported as `read5_no_rf_reply`, not a transport failure: archived controller
transmissions show that a B509/29 operation can continue through the receiver's
eBUS side without an RF response visible to this radio. `TX STATUS` separates
completed RF transmissions, RF replies, no-RF-reply observations and transport
failures. A successful RF transmission does not prove that a boiler-side eBUS
operation completed.

The firmware uses the generated field table from
`integrations/generated/integration_fields.h`. Regenerate that table before a
release with `./integrations/generate.sh`.

This adaptation reuses the architecture and ESP8266 pin profile of the GPL-3.0
`dkcsn/multical21-reader-firmware` project. This firmware is distributed under
GPL-3.0-or-later.

