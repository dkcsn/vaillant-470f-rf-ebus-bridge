# calorMATIC 470f RF-to-eBUS envelope

## Scope

This document records a passive reconstruction from 13 stored HackRF IQ
captures. It does not describe an active transmitter and does not authorize RF
or eBUS transmission. All conclusions below are based on 485 CRC-valid packets;
no invalid packet is included.

## Reconstructed layout

```text
RF packet:
length | B5 | private-id32 | destination | B5 | secondary | selector | count | data... | CRC16

Direct eBUS message represented inside it:
source-not-carried | destination | B5 | secondary | count | data...
```

The RF layer adds a private four-byte identity and inserts `selector` before the
eBUS data count. Across all 485 decoded packets:

- the RF body length equals `count + 3`;
- `selector` equals `data[0]`;
- removing only `selector` yields a structurally valid direct-mode eBUS message;
- the eBUS source-master byte is not carried and cannot be inferred uniquely
  from the RF packet.

## `B5 16` is a message family, not a scalar field

The bytes previously abbreviated as `16/02`, `16/05`, and `16/09` are selectors
inside the Vaillant `B5 16` message family. They must not be interpreted as
temperatures merely because their trailing bytes can be converted to a
plausible number.

The current public ebusd Vaillant broadcast definition documents only:

| Selector | Public meaning | Encoding |
| --- | --- | --- |
| `00` | date and time | `BTI` followed by `BDA` |
| `01` | outside temperature | `temp2`, signed little-endian `D2B` divided by 256 |

No public calorMATIC 470f definition was found for RF selectors `02`, `05`, or
`09`. They therefore remain raw observations. Firmware 0.3.0 records the full
payload and the byte offsets changed since the preceding packet in the same
identity/destination/selector group. This supports controlled correlation tests
without inventing field names.

Four live frames addressed to 0x16 on December 1 had the same layout after
the repeated 02 selector. The middle bytes match a BCD clock and calendar,
followed by two bytes compatible with the wired Vaillant DateTime model's
temp2 encoding. The final byte is unknown. The RF mapping remains provisional.

| Embedded time | Bytes at data offsets 9–10 | Signed LE / 256 (°C) |
| --- | --- | ---: |
| 15:45:02 | D3 05 | 5.8242 |
| 16:00:56 | AB 05 | 5.6680 |
| 16:15:58 | 80 05 | 5.5000 |
| 18:30:52 | 91 04 | 4.5664 |

At 18:33 the user read 4.5 °C on the controller. The last sample rounds to
that reading at half-degree resolution. This checks one display reading close
in time. A second paired reading at a different temperature would test the
mapping and the display rounding rule independently.
See the [wired DateTime definition](https://github.com/john30/ebusd-configuration/blob/master/src/vaillant/mcmode_inc.tsp)
and [temp2 type](https://github.com/john30/ebusd-configuration/blob/master/src/_templates.tsp).

Example register request:

```text
RF body:       09 29 03 29 3F 00
Direct eBUS:   15 B5 09 03 29 3F 00
                              ^^ selector 29 is retained only as data[0]
```

## Destination addresses

| Address | Packets | Evidence-backed interpretation |
| --- | ---: | --- |
| `0x15` | 468 | calorMATIC 470-family slave address; carries telemetry and register access |
| `0x08` | 8 | Vaillant boiler/BAI slave; exact dewrapped request is `08 B5 11 01 00` (Status00) |
| `0x26` | 9 | valid slave paired with master `0x21`; physical participant not identified by these captures |

Public scans frequently associate `0x26` with a VR71 in newer installations,
and older systems can use the same address for other Vaillant participants.
That does not identify this installation's `0x26` endpoint. The captured traffic
is insufficient for a product-level claim.

## The three formerly unknown packets

The decoder previously labelled three address-`0x26` packets as unknown. Their
reconstructed direct eBUS messages are:

| Occurrences | Reconstructed message | Structural interpretation |
| ---: | --- | --- |
| 2 | `26 B5 04 01 02` | `B5 04`, one-byte request, group/index `02` |
| 1 | `26 B5 04 01 03` | `B5 04`, one-byte request, group/index `03` |

They are now classified as `b504_group_request`. The group/index bytes are
known, but field semantics would normally come from the corresponding eBUS
response. Those response bytes are not present in the one-way RF packets.

## Register coverage

The captures contain 31 distinct register/offset addresses:

- 28 match the imported public calorMATIC 470 register definitions;
- `0x13/0x00`, `0x4C/0x00`, and `0xCA/0x00` remain unmapped;
- `0xCA/0x00` is observed as an unsolicited value (`00`) rather than a captured
  register read;
- no matching definitions for those three addresses were found in the current
  public `15.f47` source map, so names are intentionally not invented.

The complete generated table is in
[`../hackrf-470f/analysis/PACKET_CATALOG.md`](../hackrf-470f/analysis/PACKET_CATALOG.md).

## Reproduction

```sh
./hackrf-470f/generate_packet_catalog.sh
```

Generated outputs:

- `hackrf-470f/analysis/PACKET_CATALOG.md`
- `hackrf-470f/analysis/packet-catalog.json`
- `hackrf-470f/analysis/packet-families.csv`
- `hackrf-470f/analysis/register-observations.csv`

## References

- [eBUS background and master/slave address relationship](https://github.com/john30/ebusd/wiki/eBUS-background)
- [Public calorMATIC 470 and BAI address example](https://github.com/john30/ebusd/issues/410)
- [Public exact `10 08 B5 11 01 00` Status00 request](https://github.com/john30/ebusd-configuration/issues/637)
- [Public `B5 04` status request example](https://github.com/john30/ebusd-configuration/issues/46)
- [Public modern scan showing a VR71 at `0x26`](https://github.com/john30/ebusd-configuration/issues/585)
