# Using CalorBridge 470f

## What you can receive

CalorBridge listens to exchanges between a calorMATIC 470f display and its radio receiver. The tested board is a 4 MB ESP8266 D1 mini with an 868 MHz CC1101. It operates independently of the boiler wiring. It can expose an observed setting even if the thermostat only transmits it during startup. The available fields depend on the installation and the packets that reach the antenna.

## Install and connect

![ESP8266 D1 mini to CC1101 wiring](images/d1-mini-cc1101-wiring.svg)

1. With power removed, wire the CC1101 to the D1 mini using the [pin table](../firmware/README.md#wiring). Use 3.3 V for the radio. Connect GDO0 as well as the four SPI signals and ground.
2. Install PlatformIO Core and Node.js. In the repository root run `./integrations/generate.sh` and `pio run -d firmware`. Connect the board by USB, identify it with `pio device list`, then run `pio run -d firmware -t upload --upload-port PORT`, substituting its serial port.
3. On first boot, join the bridge's setup Wi-Fi, normally `calorbridge-470f-setup`. Open `http://192.168.4.1/setup`. Select the scanned LAN SSID, enter its password and save. Use the serial monitor at 115200 baud or the router's DHCP leases to find the LAN address. The default mDNS name is `calorbridge-470f.local`.
4. Start in observe mode. Open **Dashboard**, then **All values**. Look for an increasing packet count and a received value such as language or LCD contrast. A single startup on the test installation yielded 13 register fields. Some requests or replies can be missed even when nearby packets decode correctly.

## Reading the screens

Dashboard and All values check for new accepted packets every three seconds while visible. After a minute without a new packet the page refreshes its ages and status. An expanded list of fields stays open.

The top bar counts CRC-valid Vaillant packets accepted since boot. With an identity selected, it includes packets to and from that display. In observe mode it includes all supported Vaillant envelopes. Avg RSSI is the arithmetic mean in dBm of the latest eight accepted packet readings, or all available readings when fewer than eight have arrived. A dash means the receiver is still waiting for its first accepted packet. The dashboard also shows the latest clock and outside-temperature evidence. The compact 16/05 and 16/09 numbers are diagnostics with unknown units. Source identities in the screenshots have been redacted.

![Live 0.4.10 dashboard with active RF filter and packet counters](images/dashboard.png)

**All values** lists populated fields first. The denominator counts the public catalog entries, not the number the installation is expected to transmit. In this screenshot 13 entries have values, including the clock, date and one diagnostic. Expand **Fields awaiting data** to see the rest.

![Live 0.4.8 values page showing received settings, quality and register addresses](images/values.png)

| Quality or status | Interpretation |
|---|---|
| `confirmed_mapping` | A recognized frame carried a value with an established mapping. |
| `reply_only` | A directed reply supplied the register, offset and a supported value shape. The matching request was not captured. |
| `candidate_value` | The observation is useful for comparison, but its physical meaning or source is still being verified. |
| `not_observed` | No accepted value for this field since boot. A register mention alone cannot supply its value. |
| `stale` in the API | The last stored observation is older than five minutes. Its value can still be present. Check `age_s` before using it. |

**Setup → Display RF filter** prefills a suggestion once a single display is identified. Enabling it and saving selects both directions of that link. In observe mode the bridge can also hear other transmitters, including a separate weather source. Saving reboots the bridge and clears its in-memory readings.

## Read the local API

Set `BRIDGE` to the LAN address if mDNS is unavailable. These examples use curl and jq.

```sh
BRIDGE=http://calorbridge-470f.local
curl -fsS "$BRIDGE/diagnostics.json" | jq '{firmware_version,radio_present,packet_signal,crc_valid,filtered,fifo_overflow,queue_overflow}'
curl -fsS "$BRIDGE/api/v1/state" | jq '.fields.reg_5a_00_lcd_contrast_value'
curl -fsS "$BRIDGE/api/v1/state" | jq '[.fields | to_entries[] | select(.value.value != null)] | length'
curl -fsS "$BRIDGE/data.json" | jq '.fields | keys'
```

The embedded receiver serves field metadata at `/api/v1/fields`. Its last 24 packets are at `/api/v1/rf-packets`, packet-family summaries at `/api/v1/rf-families`, and B516 groups at `/api/v1/b516`. Raw packets can contain installation identifiers and private settings. Keep the receiver on your trusted LAN and keep unredacted capture files local.

## MQTT, Home Assistant and Fibaro HC3

In **Setup**, enable MQTT, enter the broker host, port and credentials, then save. With the default topic root, this command subscribes to state and availability messages. Replace the broker hostname and device name if you changed them.

```sh
mosquitto_sub -h BROKER -v -t 'vaillant470f/calorbridge-470f/#'
```

The ESP publishes availability and eligible field state documents. Four fields have MQTT enabled by default in this version. For Home Assistant, configure its MQTT integration to use the same broker. The repository includes [discovery templates](../integrations/generated/home-assistant-discovery.json). Substitute the device name for `__DEVICE_ID__` and match the topic root to the firmware. Publish each discovery payload retained to its specified configuration topic. Repeat with distinct discovery topics and unique IDs if installing multiple bridges. The firmware does not publish these templates automatically.

Fibaro HC3 can poll `/data.json` on the LAN. Select a key from `fields` and inspect its `value`, `quality` and `age_s` before updating an HC3 property. Preserve null as unavailable and accept boolean false as an actual reading. This release provides the HTTP data contract. A packaged HC3 Quick App and Modbus TCP server are future work.

## Heating and hot-water monitoring

Use the existing cumulative gas meter in Home Assistant as the consumption baseline. Plot daily gas use with outdoor temperature, actual room temperature and the heating schedule. Mark boiler faults, repairs and changes in occupancy. Compare days with similar weather and hot-water use before evaluating a change to the user schedule.

| Quantity | Where to look | What to verify |
|---|---|---|
| Configured hot-water target | 470f register 44/00 | Open the hot-water target screen, note the value and time, and compare with a fresh RF value. |
| Effective hot-water target and indicated tank temperature | 86/00 and 9E/00 respectively | A tank sensor and loading cycle may be required. Record both values independently. |
| Actual boiler flow and circuit 1 target | 77/00 and 3E/00 | Compare simultaneous readings during space heating. |
| Circuit 1 heating curve and room target | 31/00 and 63/00 | Compare with the corresponding circuit's display settings. |
| System water pressure, return temperature and flame status | Boiler-side eBUS candidates | Match the boiler electronics to its ebusd configuration and compare passive observations against the appliance display. |

The RF catalog identifies possible fields. The 0.4.9 decoder accepts only a limited set of reply formats. In particular, temperature replies in B509/29 still require validation. A transmitted register address alone gives no reading. The 4B/00 hot-water circuit enabled flag describes configuration and cannot establish a current tank charge. A passive eBUS adapter can observe a register only when an existing participant generates the corresponding traffic.

For the first comparison, read the configured hot-water target from the controller and the pressure from the boiler display with local timestamps. Allow the receiver to listen during a normal tank charge. Use the existing gas sensor to correlate events. Gas consumed during overlapping hot-water and space-heating demand cannot be assigned uniquely to either load.

Home Assistant can retrieve multiple RF fields with one request using its [RESTful integration](https://www.home-assistant.io/integrations/rest/). The four default MQTT discovery entities cover language, circuit names and contrast. For energy analysis use the HTTP state endpoint above and check each observation's quality and age. See [Home Assistant gas monitoring](https://www.home-assistant.io/docs/energy/gas/) and the [ebusd Vaillant boiler definitions](https://github.com/john30/ebusd-configuration/tree/master/src/vaillant).

## Troubleshooting

| Symptom | First check |
|---|---|
| Cannot find the bridge | Check DHCP or the USB serial output. The setup AP uses a different address from the LAN connection. |
| Radio present, no packets | Compare `crc_valid` over time. Check 868 MHz module, antenna, SPI and GDO0 wiring. Try placement near the Vaillant radio receiver. |
| Packets arrive, many fields remain empty | Compare requests and returned values in the packet history. Some settings appear on display startup. Check the filter and recent software/FIFO overflows. |
| Outside temperature missing or old | Check the source, age and identity-filter status. A separate weather broadcast can be excluded while display traffic continues. |
| Lost values just after OTA | State starts empty after reboot. Verify the new version and wait for fresh packets. |
| MQTT shows fewer values than the web page | Only eligible fields publish by default. Check the MQTT status badge and broker topic before adjusting the RF receiver. |

For a firmware update over the local network, follow the [USB and OTA instructions](../firmware/README.md#build-and-upload). For decoder development, see the [HackRF workflow](../hackrf-470f/README.md), [register evidence](370F_COMPARISON.md) and [live validation record](LIVE_CC1101_VALIDATION.md).
