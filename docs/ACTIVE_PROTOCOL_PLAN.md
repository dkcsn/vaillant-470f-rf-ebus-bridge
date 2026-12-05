# Active protocol plan

## Scope

The ESP8266 and the installed LaskaKit 868 MHz CC1101 use **one radio module**.
CC1101 is half-duplex. It listens in RX mode, sends one bounded frame in TX mode,
then explicitly returns to RX to receive an acknowledgement or subsequent frame.

The current firmware remains the validated `read_only` reference. Active work is
developed in a separate experimental build and is never enabled by a web request.

## Physical enable

`D1 / GPIO5` is unused by the receiver wiring. The final hardware uses a two-pin
`TX_ARM` jumper between that pin and GND as an active-low hardware consent signal.
The radio starts in RX mode regardless of jumper state. The current development
build does not require the jumper because it contains only one hard-coded,
operator-triggered test sequence. It cannot receive a payload, register address
or identity over serial or HTTP. The final active build requires all of the following
before it can issue `STX`:

1. the `TX_ARM` jumper is fitted;
2. the command came from the local serial test interface;
3. the frame matches an approved test schema and maximum length;
4. the selected test profile and 868 MHz channel are recorded in the log.

Removing the jumper prevents new transmissions and returns the radio to RX after
any completed FIFO operation. This jumper is a deliberate operator interlock in
the finished unit. It does not turn a running CC1101 into a second receiver or
physically disconnect the RF output.

![Single CC1101 active wiring with TX arm jumper](images/d1-mini-cc1101-tx-arm.svg)

## Stages

| Stage | Radio action | Environment | Outcome |
| --- | --- | --- | --- |
| A | RX capture | Existing installation | Identify directed request, response and acknowledgement shapes. |
| B | TX state transition only | Bench, antenna removed | Verify IDLE → TX → RX recovery without putting a frame into the FIFO. |
| C | Known frame on air | Shielded or isolated test setup | Establish frame length, timing and receiver acknowledgement. |
| D | One controlled request | Installation, operator present | Compare the receiver response with a prior RX capture. |
| E | Bounded read catalogue | Installation | Query only documented read registers, rate limited and logged. |

No replay is sent on the installation merely because it was captured. Frames may
contain a counter, pairing state, acknowledgement reference or configuration
change. Each candidate needs a fresh capture and a decoded purpose before Stage D.

## RF and eBUS are separate controls

RF TX can make the 470f receiver believe it has heard the room controller. It may
cause the receiver to request or publish controller-related values over eBUS.
It does not provide a general direct query channel to every boiler register.

An eBUS adapter is the interface for a boiler-value sweep. A future active eBUS
mode needs its own `BUS_TX_ARM` interlock, collision detection and a strict
read-command catalogue. It must remain electrically independent of the CC1101
radio wiring.

## First active deliverable

The current code deliverable is the dedicated
`esp8266_d1_mini_active_read5` PlatformIO build. It accepts only the serial
command `TX READ5` or the password-protected local Setup action; no arbitrary
payload, target address or identity can cause a transmission. The five frames
are constructed from the locally saved identity and a fixed table of observed
`B5 09/29` reads to endpoint `0x15`:

| Probe | Register | Why included |
| --- | --- | --- |
| Language variant | `16/00` | Single-byte response seen in the archive. |
| Heating-circuit name 1 | `3F/00` | Text response seen in the archive. |
| Heating-circuit name 2 | `3F/08` | Text response seen in the archive. |
| LCD contrast | `5A/00` | Controlled request/reply evidence, value 9. |
| Room-temperature correction | `57/00` | Verified reply address, installation value 0 K. |

The sequence emits the observed `16/08` and `16/0C` transport announcements
first, then sends three copies of each read at a conservative 550 ms interval.
This preserves the ordering and repeated-read shape of a recorded 470f startup.
A matched RF reply must reverse the captured endpoints, match the three-byte RF
identity prefix, and echo the queried register/offset. It is recorded as
`read5_reply` in the USB serial log. Absence of an RF reply is logged separately
as `read5_no_rf_reply`; it is not a transport failure because the archived
display-side trace contains no RF reply for many reads that may instead be
handled by the receiver's eBUS side. This is a development exception to the
final jumper rule, not a general-purpose RF command channel.

## Short-range PA calibration build

`esp8266_d1_mini_active_read5_bench` changes only the CC1101 power-table entry
from the normal 0 dBm setting to the TI 868 MHz +10 dBm entry. Its message
allowlist, identity requirement, test password and session-shaped `TX READ5`
sequence are exactly the same as the normal active build. It exists solely to
make a short-range HackRF capture unambiguous; it must be replaced immediately
with `esp8266_d1_mini_active_read5` after the capture.

Any measured frequency correction belongs to the individual CC1101 module, not
to a source-controlled default. The normal active build exposes a bounded
per-module calibration in Setup (default: zero), reports it in diagnostics, and
applies it to both receive and transmit tuning.
