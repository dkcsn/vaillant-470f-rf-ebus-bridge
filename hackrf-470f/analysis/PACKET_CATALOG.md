# Passive RF packet catalogue

This report is generated only from CRC-valid packets decoded from stored HackRF IQ captures. No RF transmission is performed.

## Summary

- CRC-valid packets: **485**
- Captures containing decoded packets: **13**
- Unique complete frames: **62**
- Packet families: **14**
- Observed register addresses: **31**
- Destination-address candidates: `0x15` (468), `0x08` (8), `0x26` (9)
- Identity field: one stable value in all 485 packets; raw bytes redacted.

## RF/eBUS envelope reconstruction

```text
RF:   length | B5 | <redacted-id32> | destination | B5 | secondary | selector | count | data... | CRC16
eBUS:          source (not carried) | destination | B5 | secondary | count | data...
```

The RF envelope inserts one extra `selector` byte immediately before the eBUS data count. In every decoded packet, that selector equals the first eBUS data byte. Removing only that duplicate produces a structurally valid direct-mode eBUS message in all 485 packets. The eBUS source-master byte is not present and cannot be recovered from these RF frames alone.

`0xB5` is Vaillant's documented eBUS manufacturer identifier. Its use in this RF envelope is observed; the complete RF envelope is not a published Vaillant specification.

CRC is verified as polynomial `0x8005`, initial value `0xffff`, MSB-first, over the length byte and payload. The two received CRC bytes are big-endian.

## Packet families

`??` marks a byte that varies within that family. Body positions are zero-based after the second `B5`.

| Address | Body signature | Decoder classification | Packets | Unique | Captures | Reconstructed eBUS (without source) |
| --- | --- | --- | ---: | ---: | ---: | --- |
| 0x15 | `09 29 03 29` | register_read | 280 | 23 | 7 | `15 B5 09 03 29 ?? ??` |
| 0x15 | `16 08 01 08` | transport_keepalive | 66 | 1 | 11 | `15 B5 16 01 08` |
| 0x15 | `16 0C 01 0C` | transport_keepalive | 64 | 1 | 10 | `15 B5 16 01 0C` |
| 0x15 | `16 05 04 05` | outside_temperature | 27 | 14 | 9 | `15 B5 16 04 05 ?? 01 00` |
| 0x15 | `09 0E 04 0E` | register_value | 18 | 5 | 7 | `15 B5 09 04 0E ?? 00 ??` |
| 0x08 | `11 00 01 00` | boiler_status00_request | 8 | 1 | 2 | `08 B5 11 01 00` |
| 0x15 | `16 09 04 09` | temp1_candidate | 8 | 4 | 3 | `15 B5 16 04 09 ?? 00 00` |
| 0x26 | `09 29 03 29` | register_read | 4 | 4 | 1 | `26 B5 09 03 29 ?? 00` |
| 0x15 | `09 0E 0E 0E` | register_value | 2 | 2 | 1 | `15 B5 09 0E 0E 3F ?? 4B 52 45 44 53 20 ?? 20 20 20 00` |
| 0x15 | `09 0E 10 0E` | register_value | 2 | 2 | 1 | `15 B5 09 10 0E ?? 00 20 20 20 20 20 20 20 20 20 20 20 20 00` |
| 0x26 | `04 02 01 02` | b504_group_request | 2 | 1 | 1 | `26 B5 04 01 02` |
| 0x26 | `13 04 03 04` | register_read | 2 | 2 | 1 | `26 B5 13 03 04 ?? 00` |
| 0x15 | `13 04 03 04` | register_read | 1 | 1 | 1 | `15 B5 13 03 04 58 00` |
| 0x26 | `04 03 01 03` | b504_group_request | 1 | 1 | 1 | `26 B5 04 01 03` |

## Address interpretation

The byte immediately before the second `B5` aligns with known eBUS destination addresses. This is stronger than the earlier generic route/source hypothesis:

- `0x15` is the documented slave address used by calorMATIC 470 (`scan.15`, configuration family `15.f47`). It carries normal telemetry, register reads, and register values here.
- `0x08` is the common Vaillant boiler BAI slave address (`scan.08`, configuration family `08.bai`). Its reconstructed message is exactly `08 B5 11 01 00`, the documented Status00 request. The previous outdoor-sensor/VR21 hypothesis is rejected.
- `0x26` is a valid eBUS slave address paired with master address `0x21` under the eBUS add-five rule. It carries register requests plus reconstructed `26 B5 04 01 02` and `26 B5 04 01 03` status-group requests. Its physical participant remains unproven from these captures.

The three packets previously labelled `unknown` are therefore structurally decoded: two group-`02` and one group-`03` `B5 04` requests to address `0x26`. Their response-field semantics are not present in the one-way RF packets and remain unknown.

## Observed register map

The captures contain **31** register addresses. **28** match the imported public calorMATIC 470 register definitions; **3** remain locally unmapped.

| Register/offset | Public model name | Type | Reads | Values | Destination |
| --- | --- | --- | ---: | ---: | --- |
| `0x11/0x00` | Hc1HolidayStartPeriod | date | 1 | 0 | 0x26 |
| `0x12/0x00` | Hc1HolidayEndPeriod | date | 1 | 0 | 0x26 |
| `0x13/0x00` | unmapped | unknown | 13 | 0 | 0x15 |
| `0x16/0x00` | LanguageVariant | UCH | 10 | 1 | 0x15 |
| `0x21/0x00` | Hc1BankHolidayStartPeriod | date | 1 | 0 | 0x26 |
| `0x22/0x00` | Hc1BankHolidayEndPeriod | date | 1 | 0 | 0x26 |
| `0x27/0x00` | Hc1DayTemp | temp1 | 1 | 0 | 0x26 |
| `0x30/0x00` | Hc1NightTemp | temp1 | 1 | 0 | 0x26 |
| `0x3A/0x00` | Hc1HcType | UCH | 7 | 0 | 0x15 |
| `0x3F/0x00` | HcName1 | hcname | 11 | 1 | 0x15 |
| `0x3F/0x08` | HcName2 | hcname | 8 | 1 | 0x15 |
| `0x4B/0x00` | HwcCircuitActive | yesno | 15 | 0 | 0x15 |
| `0x4C/0x00` | unmapped | unknown | 13 | 0 | 0x15 |
| `0x4D/0x00` | Hc1AutoOffMode | UCH | 14 | 0 | 0x15 |
| `0x54/0x00` | PhoneNumber | STR | 13 | 1 | 0x15 |
| `0x55/0x00` | KeyCodeforConfigMenu | code | 17 | 0 | 0x15 |
| `0x57/0x00` | RoomTempCorrection | calibrations | 11 | 0 | 0x15 |
| `0x58/0x00` | OutsideTempOffset | calibrations | 1 | 0 | 0x15 |
| `0x5A/0x00` | LcdContrastValue | UCH | 13 | 6 | 0x15 |
| `0x5C/0x00` | VR81ActiveForHc1 | yesno | 12 | 0 | 0x15 |
| `0x5E/0x00` | InstallAssistant | onoff | 15 | 0 | 0x15 |
| `0x6C/0x00` | SolModuleDetected | yesno | 13 | 0 | 0x15 |
| `0x6D/0x00` | HcMc1Detected | yesno | 11 | 0 | 0x15 |
| `0x6F/0x00` | ACTOstorDetected | yesno | 10 | 0 | 0x15 |
| `0x75/0x00` | BMUB51101HwcState | onoff | 2 | 0 | 0x15 |
| `0x85/0x00` | Hc2HcType | UCH | 11 | 0 | 0x15 |
| `0xA7/0x00` | VR81ActiveForHc2 | yesno | 15 | 0 | 0x15 |
| `0xB4/0x00` | ContactName | STR | 15 | 1 | 0x15 |
| `0xB8/0x00` | OpModeEffect | UCH | 15 | 0 | 0x15 |
| `0xBB/0x00` | ASCDetected | yesno | 16 | 0 | 0x15 |
| `0xCA/0x00` | unmapped | unknown | 0 | 11 | 0x15 |

## Privacy

The generated files omit the raw four-byte identity and redact it in example frames. Raw IQ captures and unredacted decoder output must not be published without a separate privacy review.

## External evidence

- [ebusd eBUS background: every master has a slave address obtained by adding five](https://github.com/john30/ebusd/wiki/eBUS-background)
- [Public VRC 470 example: `scan.15 = Vaillant;47000`](https://github.com/john30/ebusd/issues/410)
- [ebusd configuration convention: the file prefix is the target address](https://github.com/john30/ebusd-configuration/blob/master/README.md)
- [Public exact boiler Status00 request: `10 08 B511 01 00`](https://github.com/john30/ebusd-configuration/issues/637)
- [Public `B5 04` status request example](https://github.com/john30/ebusd-configuration/issues/46)

## Reproduce

```sh
./hackrf-470f/generate_packet_catalog.sh
```

