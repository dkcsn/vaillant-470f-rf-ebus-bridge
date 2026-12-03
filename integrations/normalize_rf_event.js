#!/usr/bin/env node

const fs = require("fs");
const path = require("path");
const readline = require("readline");

const deviceIdIndex = process.argv.indexOf("--device-id");
const deviceId = deviceIdIndex >= 0 ? process.argv[deviceIdIndex + 1] : "offline_capture";
if (!/^[a-z0-9][a-z0-9_-]{0,62}$/u.test(deviceId || "")) {
  process.stderr.write("Device ID must match ^[a-z0-9][a-z0-9_-]{0,62}$.\n");
  process.exit(2);
}

const modelPath = path.join(__dirname, "generated", "integration-model.json");
const model = JSON.parse(fs.readFileSync(modelPath, "utf8"));
const byAddress = new Map(
  model.fields
    .filter((field) => field.register)
    .map((field) => [`${field.register.toUpperCase()}/${field.offset.toUpperCase()}`, field]),
);
const byKey = new Map(model.fields.map((field) => [field.key, field]));

function stateMessage(field, event) {
  const topic = field.mqtt.state_topic_template.replace("__DEVICE_ID__", deviceId);
  const rawHex = field.sensitive ? undefined : (event.raw_hex || null);
  const payload = {
    value: event.value ?? null,
    unit: event.unit || field.unit || null,
    quality: event.kind === "standalone_register_reply" ? "reply_only" : field.quality,
    source: "rf",
    updated_at: null,
    age_s: null,
    raw_hex: rawHex,
    capture_seconds: event.seconds,
  };
  return {
    message_type: "state",
    field_key: field.key,
    topic,
    attributes_topic: field.mqtt.attributes_topic_template.replace("__DEVICE_ID__", deviceId),
    mqtt_publish_enabled: field.mqtt_enabled_default,
    retain: field.mqtt.retain,
    qos: field.mqtt.qos,
    payload: Object.fromEntries(Object.entries(payload).filter(([, value]) => value !== undefined)),
  };
}

function eventMessage(event) {
  return {
    message_type: "diagnostic_event",
    event: event.kind,
    topic: `vaillant470f/${deviceId}/event/${event.kind}`,
    retain: false,
    qos: 0,
    payload: {
      capture_seconds: event.seconds,
      destination_address: event.rf_ebus_envelope?.destination_address || null,
      direct_ebus_without_source_hex: event.rf_ebus_envelope?.direct_ebus_without_source_hex || null,
      group: event.group || null,
    },
  };
}

const input = readline.createInterface({ input: process.stdin });
input.on("line", (line) => {
  if (!line.trim()) return;
  let event;
  try {
    event = JSON.parse(line);
  } catch (error) {
    process.stderr.write(`Invalid JSON input: ${error.message}\n`);
    process.exitCode = 2;
    return;
  }

  let field = null;
  if (["rf_clock_date","rf_clock_time","rf_b504_02_schedule_candidate","rf_b516_0c_temperature_candidate"].includes(event.kind)) field = byKey.get(event.kind);
  if (["compact_1605_candidate", "b516_group_05_raw"].includes(event.kind)) field = byKey.get("rf_compact_1605_candidate");
  else if (["compact_1609_candidate", "b516_group_09_raw"].includes(event.kind)) field = byKey.get("rf_compact_1609_candidate");
  else if (event.kind === "b516_outside_temperature") field = byKey.get("rf_b516_01_outside_temp");
  else if (event.kind === "b516_weather_candidate") field = byKey.get("rf_b516_02_weather_candidate");
  else if (["paired_register_reply", "standalone_register_reply"].includes(event.kind) && event.value != null &&
           event.rf_ebus_envelope?.source_address === "0x15" &&
           event.rf_ebus_envelope?.secondary_command === "0x09" &&
           event.rf_ebus_envelope?.selector === "0x29") {
    field = byAddress.get(`${event.register}/${event.offset}`.toUpperCase());
  } else if (event.kind === "register_value" && event.register && event.offset) {
    const destination = event.rf_ebus_envelope?.destination_address;
    if (destination && destination.toUpperCase() !== "0X15") return;
    field = byAddress.get(`${event.register.toUpperCase()}/${event.offset.toUpperCase()}`);
  }

  if (field?.sensitive) return;
  if (field) {
    process.stdout.write(`${JSON.stringify(stateMessage(field, event))}\n`);
  } else if (["boiler_status00_request", "b504_group_request", "b516_group"].includes(event.kind)) {
    process.stdout.write(`${JSON.stringify(eventMessage(event))}\n`);
  }
});
