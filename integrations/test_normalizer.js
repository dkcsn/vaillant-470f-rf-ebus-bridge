#!/usr/bin/env node

const assert = require("assert");
const { spawnSync } = require("child_process");
const path = require("path");

const input = [
  { seconds: 1.5, kind: "b516_group_05_raw", value: 355, raw_hex: "630100" },
  { seconds: 2.5, kind: "register_value", register: "0x5A", offset: "0x00", value: 10, raw_hex: "0A" },
  { seconds: 3.5, kind: "register_value", register: "0xCA", offset: "0x00", value: null, raw_hex: "00" },
  { seconds: 4.5, kind: "b504_group_request", group: "0x02", rf_ebus_envelope: { destination_address: "0x26", direct_ebus_without_source_hex: "26B5040102" } },
  { seconds: 5.5, kind: "b516_outside_temperature", value: 5.5, unit: "°C", raw_hex: "8005" },
  { seconds: 6.5, kind: "register_value", register: "0x5A", offset: "0x00", value: 42, rf_ebus_envelope: { destination_address: "0x26" } },
  { seconds: 7.5, kind: "register_value", register: "0x54", offset: "0x00", value: "private" },
].map((item) => JSON.stringify(item)).join("\n");

const result = spawnSync(process.execPath, [path.join(__dirname, "normalize_rf_event.js"), "--device-id", "test_bridge"], {
  input: `${input}\n`,
  encoding: "utf8",
});
assert.strictEqual(result.status, 0, result.stderr);
const messages = result.stdout.trim().split(/\r?\n/u).map(JSON.parse);

assert.strictEqual(messages.length, 5);
assert.strictEqual(messages[0].field_key, "rf_compact_1605_candidate");
assert.strictEqual(messages[0].payload.value, 355);
assert.strictEqual(messages[0].payload.unit, null);
assert.strictEqual(messages[0].mqtt_publish_enabled, false);
assert.strictEqual(messages[0].topic, "vaillant470f/test_bridge/field/rf_compact_1605_candidate/state");
assert.strictEqual(messages[1].field_key, "reg_5a_00_lcd_contrast_value");
assert.strictEqual(messages[2].field_key, "unknown_ca_00");
assert.strictEqual(messages[2].payload.quality, "unmapped_diagnostic");
assert.strictEqual(messages[3].message_type, "diagnostic_event");
assert.strictEqual(messages[3].retain, false);
assert.strictEqual(messages[4].field_key, "rf_b516_01_outside_temp");
assert.strictEqual(messages[4].payload.value, 5.5);
assert.strictEqual(messages[4].mqtt_publish_enabled, false);

process.stdout.write(`Validated ${messages.length} normalized RF messages.\n`);

// Anonymized envelopes at the demodulator output boundary (CRC already checked).
// Exercise the CSV-to-contract path, including a delayed and an unrelated reply.
const frame = (t, src, dst, payload) =>
  `${t},38590,0,0db5010203${src}${dst}b5092903${payload}0000,unknown,,`;
const capture = [
  frame(1.0, "42", "15", "295a00"),
  frame(1.01, "15", "43", "5a0009"),
  frame(1.02, "15", "42", "5c0001"),
  frame(1.03, "15", "42", "5a0009"),
  frame(1.04, "15", "42", "5a0009"),
  frame(2.0, "42", "15", "295a00"),
  frame(2.21, "15", "42", "5a000a"),
  frame(3.0, "42", "15", "297500"),
  frame(3.02, "15", "42", "750002"),
  frame(4.0, "15", "42", "620001"),
  frame(4.1, "15", "fe", "4b0001"),
  frame(4.2, "15", "42", "4b0002"),
  frame(4.3, "15", "42", "4b0001"),
].join("\n");
const decoded = spawnSync(process.execPath, [path.join(__dirname, "../hackrf-470f/rf_to_json.js")],
  {input: capture, encoding: "utf8"});
assert.strictEqual(decoded.status, 0, decoded.stderr);
const paired = spawnSync(process.execPath, [path.join(__dirname, "normalize_rf_event.js")],
  {input: decoded.stdout, encoding: "utf8"});
assert.strictEqual(paired.status, 0, paired.stderr);
const states = paired.stdout.trim().split(/\r?\n/u).map(JSON.parse);
assert.deepStrictEqual(states.map(s => [s.field_key, s.payload.value, s.payload.quality]),
  [["reg_5a_00_lcd_contrast_value", 9, "confirmed_mapping"],
   ["reg_5a_00_lcd_contrast_value", 10, "reply_only"],
   ["reg_4b_00_hwc_circuit_active", true, "reply_only"]]);
