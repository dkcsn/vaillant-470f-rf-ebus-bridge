# CalorBridge 470f firmware

This is the first passive receiver firmware for an ESP8266 D1 mini-compatible
board with the same CC1101 wiring used by `multical21-reader-firmware`.

## Firmware versions

The current version is **0.4.10**. It supports directed register replies, automatic display identity suggestions, local HTTP and authenticated OTA. Replace `PORT` in the USB example with the serial port from `pio device list`.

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

The firmware uses the generated field table from
`integrations/generated/integration_fields.h`. Regenerate that table before a
release with `./integrations/generate.sh`.

This adaptation reuses the architecture and ESP8266 pin profile of the GPL-3.0
`dkcsn/multical21-reader-firmware` project. This firmware is distributed under
GPL-3.0-or-later.

