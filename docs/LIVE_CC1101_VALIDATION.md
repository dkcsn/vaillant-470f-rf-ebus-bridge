# Live CC1101 receiver validation

## Result

The ESP8266/CC1101 prototype has received and decoded live calorMATIC 470f RF
traffic in passive RX-only mode.

The decisive test produced:

- a peak RSSI of approximately -51 to -61 dBm at close range;
- eight CC1101 hardware-CRC-valid packets;
- zero CRC failures during the validated interval;
- one stable four-byte installation identity;
- valid transport keepalive frames;
- a compact `16/05` frame with raw bytes `67 01 00`.

## Decoder correction

The original outside-temperature interpretation was rejected on 1 December
2026. The display showed 5.5 °C while the compact value remained 358
(`66 01 00`) and stale. The apparent 3.5 °C match during the first test was a
false correlation. This family is now unitless diagnostic data until a second
controlled value-change test proves its meaning.

The installation identity is not included here because it may identify a
physical device or paired network. Firmware starts in observe mode and supports
an optional locally stored identity filter.

## Why the first profile failed

The first calculated register set used a slightly low data rate, centered the
receiver at the nominal 868.275 MHz reference, and used a narrower 102 kHz RX
filter. Continuous peak-RSSI sampling proved that strong RF energy reached the
CC1101, while no sync events occurred. This separated an RF modem mismatch from
an antenna, wiring, or identity-filter problem.

The stored HackRF captures measured approximately 38.593 kbaud and a carrier
offset of roughly +12 to +17 kHz. The corrected profile uses approximately
868.290 MHz, the measured data rate, a 203 kHz RX bandwidth, and repeated
`D3 91 D3 91` sync detection. Live CRC-valid reception began immediately.

## Safety properties retained during the test

- No CC1101 `STX` command exists in the firmware.
- `PATABLE` is written as zero at radio initialization.
- The radio watchdog reports and resets unexpected TX states.
- No eBUS connection or boiler control was used.
- MQTT and HTTP expose read-only state only.
## Firmware 0.4.0 validation on 2026-12-02

The running ESP returned 130 public fields from the state API. One second after receiving a weather packet, the API contained radio time 08:15:52, date 2026-12-02 and an outdoor-temperature candidate of 4.29 °C (raw bytes `4A 04`). No simultaneous display reading was recorded for this packet. The compact 16/05 and 16/09 values had different ages and remain unitless diagnostics.

The [archived capture audit](../hackrf-470f/analysis/FIELD_COVERAGE.md) counts register evidence separately from these live observations.

### Receiver placement test

After moving the ESP beside the Vaillant receiver, the valid-frame counter rose from 3 to 17. The reported FIFO and queue overflow counts stayed at zero. In the first 15 frames the receiver logged four short B516/08 requests, five 16-byte replies including one repeated reply, two short B516/0C requests and four four-byte replies. Three /08 request–reply intervals were 23, 23 and 21 ms. The two endpoint address bytes exchanged positions. Reply RSSI ranged from −72 to −69 dBm. This test had no simultaneous reference receiver at the original position.

Payload bytes 1–5 of the long /08 replies, counted from zero, track minute, hour, day, month and two-digit year in BCD. Local replay returned 08:22, 08:23, 08:23, 08:24 and 08:26 on 2026-12-02. The first byte stayed at 03. Its meaning and the meaning of the /0C data remain open.

Version 0.4.0 retained these replies in the raw packet endpoint but rejected them in the B516 group decoder. Version 0.4.1 accepts the two measured reply shapes and retains minute precision for this clock source. It passed host tests and an ESP8266 build. The placement measurements used 0.4.0.

### Monday schedule observation

The display showed circuit 1, Monday, with one active period from 06:00 to 22:00 and two empty periods. Around the menu observation, the ESP captured a B504/02 request to endpoint 26 followed 19 ms later by a reverse-direction reply containing `24 84 84 84 84 84 01`. The first six bytes in units of ten minutes yield 06:00–22:00, 22:00–22:00 and 22:00–22:00. The [ebusd timer template](https://github.com/john30/ebusd-configuration/blob/master/src/vaillant/_templates.tsp) provides an analogous three-period layout. The RF meaning of the seventh byte and the day or circuit selected by the request remain unverified. A read-only comparison with a day showing a different period would distinguish a specific day from a shared schedule.

### Wi-Fi update validation

The original 0.4.0 boot banner was verified over USB. After serial installation of 0.4.2, ArduinoOTA authentication succeeded but the ESP-to-host TCP connection timed out. The HTTP upload path was then installed in 0.4.3 over USB. A digest-authenticated HTTP upload transferred the 392,560-byte 0.4.4 binary over Wi-Fi. After reboot, the dashboard, diagnostics and authenticated upload page all showed the new firmware. The device reported 4,194,304 physical flash bytes, 2,752,512 free sketch bytes, and a detected CC1101. The state API exposed 131 public fields, including the schedule candidate. That field was empty immediately after reboot.

### Empty field investigation on 0.4.4

The state API contained one non-null value among 131 public keys after 459 seconds of uptime. It was the unitless B516/05 diagnostic. The family counters accounted for all 36 accepted packets. They included nine B511/00 polls to endpoint 08 and two mentions of register 75/00 at endpoint 15. Neither carried the requested field value. No frame from endpoint 08, 15 or 26 was present. A second sample at 635 seconds had 40 valid packets, 40 packet interrupts, still one populated field and still no frames from those endpoints. Identity filtering was off. The CC1101 drops bad-CRC frames in hardware, so these counts cannot establish how many transmissions were missed over the air.

The December 2 receiver-side history recorded B516/08 and B516/0C replies from 15 and a B504/02 reply from 26. The receiver can therefore hear that direction in at least one placement. The family and state counts on the Mac-side run do not establish that the boiler or controller failed to reply.

Firmware states live in RAM and reset at reboot. The catalog includes possible fields from the F47 definition. An address mention is counted independently and cannot initialize a value. The current F47 register decoder handles value-bearing B509/0E frames. A generic register read/reply decoder has not been validated against an actual matched RF pair. Until that is done the count of catalog entries cannot serve as a measure of decoded coverage.

### Receiver-side return path on 0.4.5

The receiver observed B516/0C followed by a reverse-address response after 21 ms. Payload `06 80 05 01` yields 5.50 °C from the middle two bytes as signed little-endian /256. A previous capture contained `06 40 04 01`, yielding 4.25 °C close to a separate weather reading of 4.29 °C. Firmware 0.4.5 was installed over Wi-Fi. Both HTTP state and the dashboard were checked against a new 5.50 °C packet, aged three seconds in the API. The reported display value was also 5.5 °C. The exact time of the display reading was not recorded. This field remains a candidate and has age metadata.

Later, seven public fields had received values since boot, including KREDS 1 and KREDS 2 in distinct B509/0E value frames. Some values were hours old. Total received fields is a coverage indicator, and age determines freshness for each field.

### Live register replies on 0.4.6

On 2026-12-03 the operator powered up the 470f room display while the ESP monitored the receiver passively. At 492 seconds of ESP uptime, the state API and rendered values page both showed language 4, circuit name KREDS 2, LCD contrast 9, installation assistant true and VR81 active for circuit 2 false. For contrast, the B509/29 request and response timestamps in the packet-family records differed by 18 ms. At 562 seconds the CC1101 had accepted 68 packets since ESP boot, with zero FIFO or queue overflows. The page showed eight populated fields out of 132, including the clock, date and a compact diagnostic.

The receiver-side B509/29 family records contained 17 distinct public register/offset pairs whose returned payloads matched values in previously paired IQ captures byte for byte. Five appeared as register states in the GUI. For the other twelve, the ESP recorded the reply without a corresponding request in the initial family snapshot, taken before the 40-family table filled. Examples include circuit name KREDS 1, hot-water circuit active and room temperature correction. Firmware 0.4.6 requires both directions of the exchange to promote a reply to state. The live comparison explains the gap for these twelve registers. It does not establish that the remaining catalog fields were transmitted during startup.

At the end of the observation the rendered GUI showed 9/132. The additional field was the outdoor temperature candidate at 3.43 °C. Its displayed value was not independently checked against the room controller during this run.


### Startup replay on 0.4.7

The replay combined the last recorded packet in each family with the chronological ESP packet log from the same boot. Duplicate timestamp/payload pairs were removed. The decoder and integration normalizer produced 17 distinct public register values, compared with five register values in the 0.4.6 state API. The clock, weather and compact diagnostic are excluded from both counts. The additional observations were HC1 and HC2 circuit type, the first circuit name, hot-water circuit active, HC1 auto-off mode, room temperature correction, VR81 active for HC1, solar module detection, HC/MC1 detection, actoSTOR detection, operating-mode effect and ASC detection.

The fallback accepts CRC-checked, directed replies from endpoint 15 with command B509/29. It checks the echoed register, offset, declared length and field type against addresses verified in paired recordings. A conflicting or duplicate reply during the 200 ms request window cannot use the fallback. The per-observation quality is `reply_only` for replies accepted independently. In observe mode the receiver processes the radio traffic it can hear. A configured identity filter still constrains the link used for state updates.


### On-device verification of reply-only register values

The next display startup on 0.4.7 produced 13 public register values, all marked `reply_only`. The HTTP API and rendered values page agreed on all 13, including LCD contrast 9, language 4, the second circuit name, hot-water circuit active and room temperature correction 0 K. The initial check showed 15/132 populated fields including radio time and date. A later check showed 17/132 including a weather candidate and a compact diagnostic. No FIFO or software queue overflows were reported. The previous startup replay produced 17 register values from a different capture.

### Identifying the display link

In a directed register exchange with endpoint 15, bytes 1–3 of the RF payload are the shared prefix. Byte 4 is the source endpoint and byte 5 the destination. The four-byte display filter value is the prefix followed by the display endpoint, including when the display is the destination of a reply. Firmware 0.4.8 derives the suggestion from recognized register or clock/temperature exchanges. A single observed display prefills Setup. Multiple distinct displays suppress the suggestion and leave manual selection available. The filter defaults to off. When enabled it accepts either direction with the selected prefix and endpoint. Separate weather broadcasts can originate on another link.
