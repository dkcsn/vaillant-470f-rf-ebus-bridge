# Reusing VRT 370f definitions on the calorMATIC 470f

The public VRT 370f profile defines 75 direct register/offset pairs. The F47 profile defines 124. All 73 shared addresses have matching model names and field declarations, including local enumeration values. Both import the same heating, hot-water and circulation timer templates. These counts exclude imported timer tables. The comparison covers declarations and does not establish on-air compatibility.

| Register/offset | Shared model | Evidence on this 470f |
|---|---|---|
| 16/00 | LanguageVariant | The archived value 4 maps to Danish in both profiles. |
| 3F/00 | HcName1 | Both circuit names were observed in live register writes and later recovered from paired register replies in the archived IQ. |
| 5A/00 | LcdContrastValue | Archive includes the controlled 9 → 10 → 9 change. |
| 27/00, 30/00 | Hc1DayTemp, Hc1NightTemp | Both models use temp1. Matching definitions do not identify frames addressed to a different endpoint. |
| 2F/00 | Hc1OPMode | Both enumerate auto=2, on=3, night=4 and summer=5. |

F37 contributes no definition for the unknown 13/00, 4C/00 or CA/00 addresses. Only F37 has 36/00 and 37/00 in this comparison. F47 supplies an additional 51 addresses, including OutsideTemp at 62/00. No verified 370f RF mapping for the B516/0C reply was found in the reviewed sources.

## What the RF recordings confirm

Across 15 archived 2 MS/s recordings, the two-tone demodulator recovered 196 CRC-valid B509/29 request/reply pairs for 23 distinct register/offset pairs on endpoint 15. Each reply echoed the two address bytes. The measured delay between sync words was 14–43 ms. Requests and replies must share the three-byte prefix, swap endpoints and carry the same command and group.

In the battery-resync recording, the request at 59.237471 s carried `29 5A 00`. The reverse frame at 59.256343 s carried `5A 00 09`. This directly identifies the LCD contrast value. Independently, the contrast-change recording had six B509/0E writes, including two changes to 10 and back to 9. Each received an empty acknowledgement. The value in that exchange travels in the write.

Replaying the recovered frames through the CSV decoder and integration normalizer produced 143 register states across 18 public fields. Examples include language 4, both circuit names, hot-water circuit active, room temperature correction 0 K and LCD contrast 9. The 23 observed addresses include two unmapped addresses and three private fields excluded from the integration output. Register 75/00 returned both 0 and 2. Only 0 met the boolean type definition. The 18-field count includes that valid observation. This replay measures the archived installation. The live receiver starts a fresh state history after boot.

Firmware 0.4.6 accepts typed B509/29 replies after seeing the matching request within 200 ms. Each match is consumed once. The limit provides timing margin over the observed maximum. One missing half leaves the field pending. Values acquired this way share the existing write decoder and enter the same HTTP and MQTT state path.

## Reproduce

Run `python3 hackrf-470f/compare_registers.py /path/to/15.f37.tsp /path/to/15.f47.tsp`. The verified upstream Git blob IDs are `ab1a991cfeec862d9086d8be61e386016548be56` for F37 and `c8a54f221f90172e0f3ccc7aaf0fe247f03afc31` for F47. [F37 source](https://github.com/john30/ebusd-configuration/blob/master/src/vaillant/15.f37.tsp) · [F47 source](https://github.com/john30/ebusd-configuration/blob/master/src/vaillant/15.f47.tsp)

To keep a private capture beyond the receiver's 24-frame ring, run `python3 hackrf-470f/capture_esp.py HOST /private/path/packets.ndjson --seconds 600`. Then run `python3 hackrf-470f/pair_replies.py /private/path/packets.ndjson`. The report requires swapped endpoints, the same network prefix and command, and at most 200 ms between messages. Lost or delayed packets can prevent a match.


To repeat the two-tone recovery on an individual 2 MS/s capture, build and run the following from the project root. Supply ordered timestamps from the same recording. The recovered CSV contains device-specific data and should be kept locally.

```sh
umask 077
cc -O3 hackrf-470f/decode_cc1101.c -lm -o /tmp/f47-decode
cc -O3 hackrf-470f/recover_replies.c -lm -o /tmp/f47-recover
/tmp/f47-decode recording.cs8 --weak > anchors.csv
/tmp/f47-recover recording.cs8 < anchors.csv > recovered.csv
node hackrf-470f/rf_to_json.js < recovered.csv | node integrations/normalize_rf_event.js > states.ndjson
```

The recovery pass searches a 100 ms window beginning 1 ms before each anchor, sweeps carrier offsets from −48 to +48 kHz, and validates PN9 dewhitening and CRC-16 before emitting frames. Traffic outside these windows requires a separate scan.
