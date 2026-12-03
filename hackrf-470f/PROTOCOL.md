# calorMATIC 470f radio protocol

Observed traffic uses 2-GFSK near 868.275 MHz at approximately 38.4 kbaud. The CC1101 sync word is D3 91 D3 91. After CC1101 PN9 dewhitening, frames contain a length byte, that many payload bytes and a big-endian CRC-16. The CRC covers the length byte and payload, with polynomial 0x8005 and initial value 0xFFFF.

The observed register envelope contains the following bytes in transmission order.

```text
B5  <prefix:3>  <source>  <destination>  B5  <command>  <group>  <count>  <data:count>
```

For B509/29, a request to endpoint 15 carries the selector, register and offset. A response from 15 echoes the register and offset, followed by value bytes. For example, request data `29 5A 00` and reply data `5A 00 09` give LCD contrast 9. The corresponding B509/0E write carries the value in the request and can receive an empty acknowledgement.

The decoder distinguishes a reverse-address paired reply from a standalone directed reply for a previously verified register. See [field comparison and acceptance rules](../docs/370F_COMPARISON.md) and the [subsequent live tests](../docs/LIVE_CC1101_VALIDATION.md). Compact B516/05 and /09 values remain raw diagnostics. A B504/02 reply produced a three-period schedule candidate. Its weekday and circuit association still require verification.

The [packet catalog](analysis/PACKET_CATALOG.md) and [field coverage](analysis/FIELD_COVERAGE.md) describe particular captures. A field in the F47 profile may be absent from an installation's RF traffic.
