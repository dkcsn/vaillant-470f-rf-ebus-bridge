# Changelog

All notable firmware changes are documented here. Versions follow Semantic
Versioning while the project remains experimental.

## 0.5.22 - Revision-aware HTTP integration

`GET /api/v1/integration` is a stable, read-only third-party snapshot. It
contains the same non-sensitive field contract used by MQTT plus a monotonic
revision. Repeating it with `?since=<revision>` returns `204 No Content` until
the receiver accepts another decoded RF field update. This is intentionally
poll-friendly rather than a persistent server-sent-events connection, keeping
the ESP8266 available for RF FIFO service.

## 0.5.21 - Webserver heap headroom

Packet-history retention is now 32 packets, 16 packet families and 12 B5 16
groups. These diagnostic-only caps recover several kilobytes of ESP8266 RAM
for the local webserver. RF decoding, field state, MQTT and active request
behavior are unchanged.

## 0.5.20 - Low-heap web response streaming

Dashboard, Values and Setup now stream HTML in small chunks rather than
assembling complete pages in one ESP8266 heap allocation. Diagnostics also
report free heap, largest contiguous block and fragmentation, making future
memory pressure directly observable.

## 0.5.19 - One-time active-control unlock

**Get values** no longer presents an active-read password field. A user can
instead unlock active requests once in Setup; the browser receives a random
HttpOnly, same-site session cookie that expires after 30 minutes. The fixed
request allowlist and password requirement for creating a session remain.

## 0.5.18 - Responsive local pages

The Values page now renders received fields first and loads the large pending
field list only on request. Its refresh interval is reduced to a light
15-second packet check. Setup no longer starts a Wi-Fi scan automatically;
scan is performed only when the user presses **Scan Wi-Fi**.

## 0.5.17 - In-page startup value request

The **Received since boot** card now contains a password-protected **Get
values** action. It runs only the fixed set of 22 compact configuration reads
and two transport announcements captured from a 470f startup, then refreshes
the decoded field view. It accepts neither arbitrary register addresses nor
setting writes.

## 0.5.16 - Accurate active-profile power diagnostic

Diagnostics now report the power corresponding to the configured CC1101 PA
table. The short-range bench profile’s `0xC5` table is reported as `+10 dBm`;
the ordinary bounded active profile remains `0 dBm`.

## 0.5.15 - Boiler-side configuration reply decoding

The bounded active development profile now decodes the leading scalar in
captured boiler-side `B5 13/04` response blocks. Values appear in the same
field contract and web interface as `observed_b513_reply`. The trailing seven
bytes are deliberately preserved as packet history only: their grouping has
not yet been independently mapped. This release also ensures that a returned
curve or unsigned integer is never labelled as a confirmed mapping solely
because it was received in a reply.

## 0.5.14 - Full observed startup configuration reads

The active development profile extends the single `B5 13/04` read to the fixed
set of compact configuration requests observed during a 470f startup. It
remains password-gated, uses no arbitrary register or payload input, and sends
only reads derived from that captured sequence.

## 0.5.13 - Single observed compact request

The active development build can send one password-protected copy of the
captured `B5 13/04` controller-startup request for frost delay (`1A/00`). It
uses a fixed observed envelope and target, accepts no arbitrary payload, and
only records transport completion plus accepted RF packets during a 500 ms
observation window. It does not send a setting write or a sweep.

## 0.5.12 - Startup request visibility

The controller's observed `B5 13/04` compact register requests now count as
register mentions regardless of whether they target the RF receiver, boiler or
an auxiliary module. The All values view can therefore distinguish a field the
470f requested during startup from a field whose value was not radio-visible.
No additional RF transmission is introduced.

## 0.5.11 - Auditable identity filtering

Identity filtering now makes its source-versus-destination decision explicitly
at packet decode time and records accepted and rejected totals in
`/diagnostics.json`. The strict four-byte source match and three-byte-link plus
destination match preserve the selected-display boundary while making any
future filter mismatch diagnosable without exposing the identity itself.

## 0.5.10 - Display-originated setting updates

Controller writes in the captured `B5 09/0E` format now decode independently
of their destination endpoint. This covers the calorMATIC 470f's display-to-
heat-generator (`0x26`) setting updates, which were previously retained in
packet history but omitted from the field state API, MQTT contract and web UI.
The controlled 22.0 °C ↔ 22.5 °C comparison confirmed `30/00` as Circuit 1
night-temperature (`temp1`, 0.5 °C steps).

## 0.5.9 - Longer, privacy-preserving RF trace

The local packet-history ring now retains 64 CRC-valid frames instead of 24,
which makes controlled display comparisons substantially less timing-sensitive.
The local history API and Hardware page redact the known controller contact
number envelope (`B5 09/0E`, register `54/00`) rather than exposing its text
payload on the LAN.

## 0.5.8 - Synthesizer-wide RX/TX frequency correction

Frequency calibration now uses the CC1101's signed `FSCTRL0.FREQOFF` register,
which adjusts the shared synthesizer rather than changing only the low byte of
the base frequency word. This makes the correction explicitly RX-and-TX-wide,
uses 1.586914 kHz steps with a 26 MHz crystal, and retains the unmodified base
channel word. Stored 0.5.7 FREQ0-step values are migrated automatically while
preserving their physical frequency correction.

## 0.5.7 - Per-module RF frequency calibration

The active build stores a CC1101 frequency offset locally in Setup rather than
hard-coding a measured crystal correction into public firmware. The setting
defaults to zero, applies to RX and TX, is bounded to ±120 synthesizer steps,
and is included in `/diagnostics.json` together with the effective frequency
register byte. A calibration change has its own save-and-reboot endpoint, so it
cannot overwrite Wi-Fi, identity-filter, MQTT, or password settings.

## 0.5.6 - Session-shaped RF read probe

The bounded active read experiment now precedes its five fixed B509/29 reads
with the two observed B516 transport announcements, emits three copies of each
read at the recorded startup cadence, and follows the captured configuration
order. It distinguishes completed RF transmission, observed RF replies,
no-RF-reply observations and transport failures. The change corrects the prior
assumption that lack of an RF reply proves failure; the display-side capture
shows that many B509/29 requests do not have a radio-visible return frame.

## 0.4.10 - Automatic refresh

Dashboard and All values check for new accepted packets every three seconds while visible and refresh at least once per minute while connected. The values list preserves its expanded state.

## 0.4.9 - Filtered packet signal in the top bar

The shared header shows the count and rolling mean RSSI of accepted packets. The dashboard RF packet card has been removed. The diagnostics API exposes the same count, sample size and mean in `packet_signal`.

## 0.4.8 - Display RF identity in the web interface

The page header shows filter status and the selected or detected display identity. Setup suggests a value when the receiver has identified one display. The optional filter follows both directions of the selected link. The dashboard lists observed source IDs and packet counts.

## 0.4.7 - Register values from receiver replies

Self-describing B509/29 replies can now populate 18 previously verified public register addresses. The values page and integrations mark these observations as `reply_only`. Matching request/reply pairs keep their confirmed mapping. Replaying the captured display startup populated 17 public register fields, including both circuit names.

## 0.4.6 - Paired register replies

The passive receiver decodes B509/29 replies when the two endpoints, network prefix, echoed register/offset and timing match the request. Replaying archived recordings produced 18 public register fields. See [the verified exchanges and reproduction commands](docs/370F_COMPARISON.md).

## 0.4.5 - Receiver-side temperature observations

The observed B516/0C reply from endpoint 15 contains a candidate signed temperature between two marker bytes. The field retains its capture provenance and stays out of automatic MQTT publication. The dashboard shows it separately from the weather packet. The values page shows received fields first and reports how many public fields have a value since boot.

## 0.4.4 - Update verification

The firmware upload page shows available update space. Upload clients can
provide an expected sketch checksum with the optional `md5` query parameter.

## 0.4.3 - Browser uploads and observed schedule periods

Authenticated firmware upload is available on the hardware page. A seven-byte B504/02 reply from endpoint 26 feeds a diagnostic three-period schedule candidate. The selected circuit and weekday require a second display comparison.

## 0.4.2 - Local Wi-Fi firmware updates

The receiver supports password-authenticated ArduinoOTA on the connected LAN.
Radio reply decoding from 0.4.1 is included.

## 0.4.1 - Receiver replies

Retain the observed B516/08 and B516/0C reply forms even when the payload
starts with data. The 16-byte /08 reply updates radio date and time at
minute precision. The four-byte /0C reply remains available as raw data.

## 0.4.0 - F47 field coverage

The register catalog includes 124 F47 addresses and counts observed register
mentions separately from values. Schedule messages use a separate B515
namespace. Radio clock and calendar observations are available on the dashboard
and in the state API. Large HTTP responses stream in chunks on the ESP8266.

## 0.3.1 - Outdoor temperature candidate

Three CRC-valid packets to destination 0x16 carried clock-like fields followed
by D3 05, AB 05 and 80 05. Applying the Vaillant DateTime/temp2 layout gives
5.824, 5.668 and 5.500 °C. Dashboard and HTTP expose these as candidates.
Timestamped display comparisons are still needed to verify the RF mapping.

## 0.3.0 - B5 16 protocol visibility

- replace the narrow `16/05` and `16/09` dispatch path with a generic `B5 16`
  parser that retains every selector, payload, identity, destination, count,
  occurrence count, and changed byte offset;
- expose the observations in the web interface, serial NDJSON, and the new
  read-only `/api/v1/b516` endpoint;
- implement the public ebusd `B5 16/01` `temp2` mapping as signed
  little-endian 1/256 degrees Celsius, while keeping it disabled in default
  integrations until it is observed and compared locally;
- keep selectors `02`, `05`, and `09` explicitly raw because no public
  calorMATIC 470f definition has been found for their RF extension payloads;
- retain the historical `16/05` and `16/09` numeric candidates only for
  capture compatibility and label them as diagnostics rather than values.

## 0.2.3 - Wi-Fi reconnect diagnostics

- retry the saved station network every 15 seconds after a disconnect while
  keeping the local setup access point available;
- expose connection state, setup-AP state, and the current IP address through
  the diagnostics endpoint;
- log Wi-Fi state transitions and reconnect attempts on serial without changing
  the passive RF receive path.

## 0.2.2 - Public outside-temperature register candidate

- add the public `0x62/0x00` `OutsideTemp` register definition using the known
  `tempsensor` representation (signed little-endian 1/16 °C plus sensor state);
- add an RF-family endpoint to retain the latest sample and count for each
  observed packet family during controlled decoder tests;
- keep the field disabled in default integrations until it is observed and
  verified against the physical display.

## 0.2.1 - Decoder correction and packet history

- reject the former `16 05 04 05` outside-temperature interpretation after a
  live 5.5 °C display comparison remained at raw value 358;
- expose `16/05` and `16/09` only as unitless diagnostic candidates;
- remove both candidates from default MQTT, Home Assistant, and Fibaro output;
- add a 24-packet local history endpoint at `/api/v1/rf-packets`;
- emit passive raw packet NDJSON on serial for reproducible analysis;
- mark field values stale after five minutes without a new observation.

The CC1101 P0/P1 receive path remained healthy during the comparison: 344
CRC-valid packets, zero FIFO/queue overflow, and zero SPI timeouts.

## 0.2.0 - P0/P1 reliability candidate

- use the CC1101 GDO0 CRC-valid packet interrupt instead of both sync edges;
- enable hardware CRC autoflush for rejected frames;
- keep the CC1101 continuously in RX after valid packets;
- drain the RF FIFO before decoding through an eight-packet fixed RAM queue;
- add bounded SPI transactions, timeout counters, and an RX-only strobe allowlist;
- make Wi-Fi association and Wi-Fi scanning non-blocking;
- reduce background RSSI polling from 500 Hz to 20 Hz;
- defer MQTT connection attempts to RF-idle windows and bound socket timeout;
- expose firmware version and reliability counters through diagnostics.

This version requires live verification before it is marked stable or
published as a release.

## 0.1.0 - Live-validated baseline

- first working ESP8266 and CC1101 passive receiver;
- received CRC-valid calorMATIC 470f packets at approximately 868.290 MHz;
- decoded the observed outside-temperature packet family;
- provided local HTTP, MQTT, and setup interfaces.

Version 0.1.0 is the known-working reference used for comparison with 0.2.0.
