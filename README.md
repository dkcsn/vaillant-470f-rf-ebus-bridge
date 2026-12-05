# CalorBridge 470f

Unofficial community project for passive monitoring of the Vaillant calorMATIC 470f. A CC1101 radio and ESP8266 decode thermostat traffic locally and expose observations through a web dashboard, HTTP and MQTT. The project includes Home Assistant discovery templates, a Fibaro HC3 polling contract and a separate wired eBUS prototype. CalorBridge is independent of Vaillant.

Firmware **0.4.10** runs on the ESP8266 D1 mini and CC1101. On a tested 470f startup the receiver decoded 13 register values live. The web interface shows the detected display identity and filter status. The ESP32-C3 carrier and the wired eBUS input are separate development targets.

The installed CC1101 is a single half-duplex radio. The normal firmware is
RX-only. The separately built `esp8266_d1_mini_active_read5` profile performs
only a bounded, password-gated fixed read sequence during protocol research;
it cannot accept arbitrary RF payloads. Final hardware adds a physical
`TX_ARM` jumper. See the [active protocol plan](docs/ACTIVE_PROTOCOL_PLAN.md)
and [per-module RF calibration notes](docs/RF_CALIBRATION.md).

![Single-CC1101 experimental TX wiring](docs/images/d1-mini-cc1101-tx-arm.svg)

## Dashboard and setup

![CalorBridge 470f live receiver dashboard, with installation identifiers redacted](docs/images/dashboard.png)

The [user guide](docs/USER_GUIDE.md) covers USB installation, Wi-Fi onboarding, register quality, MQTT, Home Assistant, Fibaro HC3 and troubleshooting. See the [live values screen](docs/USER_GUIDE.md#reading-the-screens) for examples of decoded settings.

## Build and test

Install Node.js and PlatformIO Core. Run these commands from the repository root.

```sh
./integrations/generate.sh
pio run -d firmware
```

Follow the [firmware guide](firmware/README.md) for wiring and local Wi-Fi setup. The [live test record](docs/LIVE_CC1101_VALIDATION.md) distinguishes verified values from candidate interpretations.
The [RF calibration record](docs/RF_CALIBRATION.md) describes how individual
CC1101 modules are measured without publishing site-specific offsets.

## Current hardware

The first live firmware target is an ESP8266EX with 4 MB flash and a CC1101
868 MHz module. It reuses the proven ESP8266 pin profile from the
`multical21-reader-firmware` project while replacing the wireless M-Bus decoder
with the passively observed calorMATIC 470f transport.

![D1 mini and CC1101 wiring](docs/images/d1-mini-cc1101-wiring.svg)

The planned production target remains an ESP32-C3 carrier with two independent
passive inputs:

- CC1101 receiver for the calorMATIC 470f wireless link;
- isolated or separately powered eBUS-TTL adapter with physical TX disconnect.

## Repository map

- [VRC 700 cross-reference](docs/VRC700_CROSS_REFERENCE.md) — shared Vaillant
  controller concepts, with strict protection against copying incompatible
  VRC 700 wire addresses into the observed calorMATIC 470f RF protocol.

- `firmware/`: ESP8266 receiver, onboarding, local UI, HTTP, and MQTT;
- `hackrf-470f/`: reproducible HackRF capture and decoder tools;
- `integrations/`: canonical field contract shared by firmware, MQTT, HTTP,
  Home Assistant, and Fibaro;
- `hardware/`: receiver and future ESP32-C3/eBUS hardware notes;
- `ebus/`: eBUS adapter production preparation;
- `docs/`: protocol and identity research notes.

## RF identity handling

The header shows whether the RF filter is active. In observe mode the receiver uses directed register and clock/temperature exchanges to identify the display. Setup prefills the eight hexadecimal digits when it has seen a single display. If several displays are present, enter the intended identity manually. Select **Enable 4-byte RF identity filter** and save to activate it.

The four bytes consist of the three-byte prefix observed on the link and the display endpoint. A reverse-direction frame has the receiver endpoint in the source position. Filtering follows the selected display in both directions. Separate weather broadcasts can use a different prefix. The default is observe mode, and the firmware contains no installation-specific default identity.

## Read-only interfaces

```text
GET /api/v1/state
GET /api/v1/integration
GET /api/v1/fields
GET /data.json
GET /diagnostics.json
GET /api/v1/rf-packets
GET /api/v1/rf-families
GET /api/v1/b516
```

The embedded receiver publishes availability and retained state messages for eligible fields. There are no command
topics in the read-only phase.

`/api/v1/integration` is the recommended third-party endpoint. It is a
non-sensitive JSON snapshot with a monotonic `revision`. A client first reads
the snapshot, then polls with `?since=<revision>`; the bridge returns `204 No
Content` until it accepts a new decoded RF field update. This is the HTTP
equivalent of waiting for an MQTT state publication.

## Safety boundary

- The normal receiver firmware has no transmit API or `STX` command path.
- The separately built active profile is limited to its reviewed fixed read
  sequence and is intended for controlled protocol research only.
- `PATABLE` is forced to zero during every radio initialization.
- The radio watchdog reports and resets unexpected TX states.
- The first eBUS test must use separate power and a physically disconnected TX.
- Boiler safety functions are never replaced or modified by this project.

## License and attribution

See [LICENSE](LICENSE) and [third-party notices](THIRD_PARTY.md) for software, data and hardware terms.
