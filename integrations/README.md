# Integration data model

This directory defines the read-only contract shared by the planned ESP32-C3
firmware, MQTT, Home Assistant, HTTP clients, and Fibaro HC3.

## Design rules

- Stable field keys do not depend on translated display names.
- Every state includes source, quality, update time, age, and optional raw data.
- No command topics are defined while the project is read-only.
- The model contains 124 mapped register fields, three unmapped register diagnostics and eight RF fields.
- Registers `0x13/0x00`, `0x4C/0x00`, and `0xCA/0x00` are diagnostic fields;
  their semantics are not guessed.
- Phone number and installer contact fields are marked sensitive and disabled by
  default for MQTT, Home Assistant, and Fibaro.
- Home Assistant discovery is enabled by default only when a non-sensitive,
  mapped value has actually been observed.
- Candidate values remain available through local HTTP diagnostics but are not
  published to MQTT, Home Assistant, or Fibaro by default.

## MQTT contract

Replace `__DEVICE_ID__` with a locally generated, non-secret bridge identifier.

```text
vaillant470f/__DEVICE_ID__/status
vaillant470f/__DEVICE_ID__/field/<field-key>/state
vaillant470f/__DEVICE_ID__/field/<field-key>/attributes
```

State payload:

```json
{
  "value": 10,
  "unit": null,
  "quality": "confirmed_mapping",
  "source": "rf",
  "updated_at": "2026-12-01T12:00:00Z",
  "age_s": 2,
  "raw_hex": "0A"
}
```

The embedded firmware publishes retained state. Attribute and discovery topics are also described by the integration templates. The availability topic contains
`online` or `offline`. There are deliberately no write or command topics.

## HTTP and Fibaro

The common API is:

```text
GET /api/v1/state
GET /api/v1/fields
GET /api/v1/fields/<register>/<offset>   (offline Node bridge only)
GET /data.json
```

Fibaro HC3 should poll `/data.json` and use the stable keys listed in
`generated/fibaro-data-example.json`. Unobserved fields may contain null. Stale embedded readings retain their last value and report age and quality.

## Generate

Regenerate the integration model using the checked-in catalog. Rebuilding the packet catalog separately requires local captures.

```sh
./integrations/generate.sh
```

Generation runs structural safety checks: unique keys, exactly three unmapped
diagnostic registers, no command topics, and no default discovery for sensitive
or candidate fields.

Outputs:

- `generated/integration-model.json`: canonical field metadata and contracts;
- `generated/field-map.csv`: compact implementation table;
- `generated/home-assistant-discovery.json`: default discovery payloads;
- `generated/fibaro-data-example.json`: stable `/data.json` shape.
- `generated/integration_fields.h`: firmware field metadata generated from the
  same canonical model.

## Offline decoder pipeline

The stored IQ captures can be converted into the same state messages without
publishing anything:

```sh
./hackrf-470f/decode_cc1101 capture.cs8 \
  | node ./hackrf-470f/rf_to_json.js \
  | node ./integrations/normalize_rf_event.js --device-id offline_capture
```

The normalizer writes NDJSON envelopes containing the target MQTT topic and
payload. It never connects to a broker. `B5 11` and `B5 04` requests are emitted
as non-retained diagnostic events, not state sensors.

To feed those contract messages into the shared in-memory state store, local
HTTP API, and broker-neutral MQTT publish stream:

```sh
./hackrf-470f/decode_cc1101 capture.cs8 \
  | node ./hackrf-470f/rf_to_json.js \
  | node ./integrations/normalize_rf_event.js --device-id bench \
  | node ./integrations/contract_bridge.js --bind 127.0.0.1 --port 8787
```

The bridge emits MQTT publish envelopes to stdout; it does not connect to a
broker. While it runs, the read-only endpoints are available at
`http://127.0.0.1:8787/api/v1/state`, `/api/v1/fields`, `/data.json`, and
`/diagnostics.json`. Sensitive contact fields are excluded unless the explicit
`--include-sensitive` option is supplied.
