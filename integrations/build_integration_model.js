#!/usr/bin/env node

const fs = require("fs");
const path = require("path");

const replyAddresses = new Set(require("../hackrf-470f/verified-reply-addresses.json"));
const projectRoot = path.resolve(__dirname, "..");
const observationsPath = path.join(projectRoot, "hackrf-470f", "analysis", "register-observations.csv");
const outputDirectory = path.join(__dirname, "generated");

function parseCsvLine(line) {
  const values = [];
  let value = "";
  let quoted = false;
  for (let index = 0; index < line.length; index++) {
    const character = line[index];
    if (quoted) {
      if (character === '"' && line[index + 1] === '"') {
        value += '"';
        index++;
      } else if (character === '"') {
        quoted = false;
      } else {
        value += character;
      }
    } else if (character === '"') {
      quoted = true;
    } else if (character === ",") {
      values.push(value);
      value = "";
    } else {
      value += character;
    }
  }
  values.push(value);
  return values;
}

function readCsv(filePath) {
  const lines = fs.readFileSync(filePath, "utf8").trim().split(/\r?\n/u);
  const headers = parseCsvLine(lines[0]);
  return lines.slice(1).map((line) => {
    const values = parseCsvLine(line);
    return Object.fromEntries(headers.map((header, index) => [header, values[index] || ""]));
  });
}

function csvEscape(value) {
  const text = value === null || value === undefined ? "" : String(value);
  return /[",\n]/u.test(text) ? `"${text.replace(/"/gu, '""')}"` : text;
}

function writeCsv(filePath, columns, rows) {
  const lines = [columns.join(",")];
  for (const row of rows) lines.push(columns.map((column) => csvEscape(row[column])).join(","));
  fs.writeFileSync(filePath, `${lines.join("\n")}\n`);
}

function cppString(value) {
  if (value === null || value === undefined) return "nullptr";
  return `"${String(value).replace(/\\/gu, "\\\\").replace(/"/gu, '\\"')}"`;
}

function slug(value) {
  return value
    .replace(/([a-z0-9])([A-Z])/gu, "$1_$2")
    .replace(/[^a-zA-Z0-9]+/gu, "_")
    .replace(/^_+|_+$/gu, "")
    .toLowerCase();
}

function categoryFor(model, mapped) {
  if (!mapped) return "diagnostic_unknown";
  if (/^(Hc1|HcName1)/u.test(model)) return "heating_circuit_1";
  if (/^(Hc2|HcName2|VR81ActiveForHc2)/u.test(model)) return "heating_circuit_2";
  if (/^(Hwc|BMUB51101Hwc)/u.test(model)) return "domestic_hot_water";
  if (/(Detected|VR81Active)/u.test(model)) return "system_topology";
  if (/(Temp|Correction|Offset)/u.test(model)) return "temperature";
  return "device_configuration";
}

function unitFor(valueType) {
  if (["temp", "temp1", "tempsensor"].includes(valueType)) return "°C";
  if (["calibration", "calibration1", "calibrations"].includes(valueType)) return "K";
  return null;
}

function homeAssistantFor(field) {
  const binary = ["yesno", "onoff"].includes(field.value_type);
  const component = binary ? "binary_sensor" : "sensor";
  const payload = {
    name: field.name,
    unique_id: `vaillant_470f_${field.key}`,
    object_id: `vaillant_470f_${field.key}`,
    state_topic: field.mqtt.state_topic_template,
    availability_topic: "vaillant470f/__DEVICE_ID__/status",
    payload_available: "online",
    payload_not_available: "offline",
    value_template: binary
      ? "{{ 'ON' if value_json.value else 'OFF' }}"
      : "{{ value_json.value }}",
    json_attributes_topic: field.mqtt.attributes_topic_template,
    entity_category: field.diagnostic ? "diagnostic" : undefined,
    device: {
      identifiers: ["vaillant470f___DEVICE_ID__"],
      name: "Vaillant calorMATIC 470f bridge",
      manufacturer: "Open hardware project",
      model: "ESP32-C3 RF/eBUS bridge",
    },
  };
  if (field.unit) payload.unit_of_measurement = field.unit;
  if (field.unit === "°C") {
    payload.device_class = "temperature";
    payload.state_class = "measurement";
  }
  return {
    component,
    discovery_topic_template: `homeassistant/${component}/vaillant470f_${field.key}/config`,
    enabled_by_default: field.home_assistant_enabled_default,
    payload: Object.fromEntries(Object.entries(payload).filter(([, value]) => value !== undefined)),
  };
}

const observations = readCsv(observationsPath);
const f47 = readCsv(path.join(projectRoot, "hackrf-470f/f47-register-map.csv"))
  .filter(row => row.source_file === "15.f47.tsp");
for (const row of f47) {
  if (observations.some(o => o.register.toUpperCase() === row.register.toUpperCase() &&
                             o.offset.toUpperCase() === row.offset.toUpperCase())) continue;
  observations.push({ ...row, models: row.model, value_types: row.value_type,
    destination_addresses: "0x15", read_count: 0, value_count: 0, capture_count: 0 });
}
const fields = observations.map((row) => {
  const mapped = Boolean(row.models);
  const register = row.register.toUpperCase().replace("0X", "0x");
  const offset = row.offset.toUpperCase().replace("0X", "0x");
  const model = mapped ? row.models.split("|")[0] : null;
  const key = mapped
    ? `reg_${register.slice(2).toLowerCase()}_${offset.slice(2).toLowerCase()}_${slug(model)}`
    : `unknown_${register.slice(2).toLowerCase()}_${offset.slice(2).toLowerCase()}`;
  const valueType = mapped ? row.value_types.split("|")[0] : null;
  const sensitive = /PhoneNumber|ContactName|KeyCodeforConfigMenu/u.test(model || "");
  const valueObserved = Number(row.value_count) > 0;
  const field = {
    key,
    name: model || `Unknown register ${register}/${offset}`,
    model,
    register,
    offset,
    destination_addresses: row.destination_addresses.split("|").filter(Boolean),
    category: categoryFor(model || "", mapped),
    value_type: valueType,
    unit: unitFor(valueType),
    quality: mapped ? "confirmed_mapping" : "unmapped_diagnostic",
    diagnostic: !mapped,
    sensitive,
    read_only: true,
    observations: {
      read_requests: Number(row.read_count),
      values: Number(row.value_count),
      value_observed: valueObserved,
      capture_count: Number(row.capture_count),
    },
    mqtt_enabled_default: mapped && valueObserved && !sensitive,
    home_assistant_enabled_default: mapped && valueObserved && !sensitive,
    http: {
      field_path: `/api/v1/fields/${register.slice(2)}/${offset.slice(2)}`,
      json_path: `$.fields.${key}`,
    },
    fibaro: {
      json_path: `$.fields.${key}.value`,
      enabled_by_default: mapped && valueObserved && !sensitive,
    },
    mqtt: {
      state_topic_template: `vaillant470f/__DEVICE_ID__/field/${key}/state`,
      attributes_topic_template: `vaillant470f/__DEVICE_ID__/field/${key}/attributes`,
      retain: true,
      qos: 0,
    },
  };
  field.home_assistant = homeAssistantFor(field);
  return field;
});

// Public F47 mapping needed for live discovery even though the historical
// HackRF captures did not contain a decoded value response for this register.
// It remains disabled in integrations until a value is actually observed.
if (!fields.some((field) => field.register === "0x62" && field.offset === "0x00")) {
  const outsideTemperature = {
    key: "reg_62_00_outside_temp",
    name: "OutsideTemp",
    model: "OutsideTemp",
    register: "0x62",
    offset: "0x00",
    destination_addresses: ["0x15"],
    category: "temperature",
    value_type: "tempsensor",
    unit: "°C",
    quality: "confirmed_mapping",
    diagnostic: false,
    sensitive: false,
    read_only: true,
    observations: { read_requests: 0, values: 0, value_observed: false, capture_count: 0 },
    mqtt_enabled_default: false,
    home_assistant_enabled_default: false,
    http: { field_path: "/api/v1/fields/62/00", json_path: "$.fields.reg_62_00_outside_temp" },
    fibaro: { json_path: "$.fields.reg_62_00_outside_temp.value", enabled_by_default: false },
    mqtt: {
      state_topic_template: "vaillant470f/__DEVICE_ID__/field/reg_62_00_outside_temp/state",
      attributes_topic_template: "vaillant470f/__DEVICE_ID__/field/reg_62_00_outside_temp/attributes",
      retain: true,
      qos: 0,
    },
  };
  outsideTemperature.home_assistant = homeAssistantFor(outsideTemperature);
  fields.push(outsideTemperature);
}

// Public Vaillant broadcast mapping from ebusd-configuration/broadcast.tsp:
// B5 16, selector 0x01, temp2 (signed little-endian D2B, 1/256 degC).
// The field remains disabled by default until this exact group is observed on
// the local 470f RF link and compared with the physical controller display.
const b516OutsideTemperature = {
  key: "rf_b516_01_outside_temp",
  name: "B5 16/01 outside temperature",
  model: "B516OutsideTemp",
  register: null,
  offset: null,
  destination_addresses: [],
  category: "rf_documented",
  value_type: "temp2",
  unit: "°C",
  quality: "public_mapping_unobserved_locally",
  diagnostic: false,
  sensitive: false,
  read_only: true,
  observations: { read_requests: 0, values: 0, value_observed: false, capture_count: 0 },
  mqtt_enabled_default: false,
  home_assistant_enabled_default: false,
  http: { field_path: "/api/v1/b516/01", json_path: "$.fields.rf_b516_01_outside_temp" },
  fibaro: { json_path: "$.fields.rf_b516_01_outside_temp.value", enabled_by_default: false },
  mqtt: {
    state_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_b516_01_outside_temp/state",
    attributes_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_b516_01_outside_temp/attributes",
    retain: true,
    qos: 0,
  },
};
b516OutsideTemperature.home_assistant = homeAssistantFor(b516OutsideTemperature);
fields.push(b516OutsideTemperature);

const weatherKey = "rf_b516_02_weather_candidate";
const weatherCandidate = {
  ...b516OutsideTemperature, key: weatherKey, name: "B5 16/02 outdoor temperature candidate",
  model: "Outdoor temperature candidate", destination_addresses: ["0x16"],
  category: "rf_weather_candidate", quality: "candidate_value", diagnostic: true,
  observations: { read_requests: 0, values: 3, value_observed: true, capture_count: 1 },
  http: { field_path: "/api/v1/state", json_path: `$.fields.${weatherKey}` },
  fibaro: { json_path: `$.fields.${weatherKey}.value`, enabled_by_default: false },
  mqtt: { ...b516OutsideTemperature.mqtt,
    state_topic_template: `vaillant470f/__DEVICE_ID__/field/${weatherKey}/state`,
    attributes_topic_template: `vaillant470f/__DEVICE_ID__/field/${weatherKey}/attributes` },
};
weatherCandidate.home_assistant = homeAssistantFor(weatherCandidate);
fields.push(weatherCandidate);

const replyTempKey = "rf_b516_0c_temperature_candidate";
const replyTemp = {
  ...weatherCandidate, key: replyTempKey, model: "B5 16/0C reply temperature candidate",
  name: "B5 16/0C reply temperature candidate", destination_addresses: [],
  observations: { value_observed: true },
  http: { field_path: "/api/v1/state", json_path: "$.fields." + replyTempKey },
  fibaro: { json_path: "$.fields." + replyTempKey + ".value", enabled_by_default: false },
  mqtt: { ...weatherCandidate.mqtt,
    state_topic_template: weatherCandidate.mqtt.state_topic_template.replace(weatherKey,replyTempKey),
    attributes_topic_template: weatherCandidate.mqtt.attributes_topic_template.replace(weatherKey,replyTempKey) },
};
replyTemp.home_assistant = homeAssistantFor(replyTemp);
fields.push(replyTemp);

for (const name of ["time", "date"]) {
  const key = "rf_clock_" + name;
  const field = { ...weatherCandidate, key, model: "Radio " + name, name: "Radio " + name,
    category: "rf_clock", quality: "observed_mapping", diagnostic: false,
    value_type: "STR", unit: null, destination_addresses: ["0x15", "0x16", "0xFE"],
    http: {field_path: "/api/v1/state", json_path: "$.fields." + key},
    fibaro: {json_path: "$.fields." + key + ".value", enabled_by_default: false},
    mqtt: {...weatherCandidate.mqtt,
      state_topic_template: weatherCandidate.mqtt.state_topic_template.replace(weatherKey,key),
      attributes_topic_template: weatherCandidate.mqtt.attributes_topic_template.replace(weatherKey,key)} };
  field.home_assistant = homeAssistantFor(field);
  fields.push(field);
}

const scheduleKey = "rf_b504_02_schedule_candidate";
const schedule = {
  ...weatherCandidate, key: scheduleKey, name: "B5 04/02 schedule candidate",
  model: "Schedule periods (day unverified)", category: "rf_schedule_candidate",
  value_type: "STR", unit: null, destination_addresses: [],
  observations: { read_requests: 1, values: 1, value_observed: true, capture_count: 1 },
  http: { field_path: "/api/v1/state", json_path: "$.fields." + scheduleKey },
  fibaro: { json_path: "$.fields." + scheduleKey + ".value", enabled_by_default: false },
  mqtt: { ...weatherCandidate.mqtt,
    state_topic_template: weatherCandidate.mqtt.state_topic_template.replace(weatherKey,scheduleKey),
    attributes_topic_template: weatherCandidate.mqtt.attributes_topic_template.replace(weatherKey,scheduleKey) }
};
schedule.home_assistant = homeAssistantFor(schedule);
fields.push(schedule);

const compact1605 = {
  key: "rf_compact_1605_candidate",
  name: "Compact 16/05 candidate",
  model: "Compact1605Candidate",
  register: null,
  offset: null,
  destination_addresses: ["0x15"],
  category: "diagnostic_candidate",
  value_type: "signed_le24_candidate",
  unit: null,
  quality: "candidate_value",
  diagnostic: true,
  sensitive: false,
  read_only: true,
  observations: { read_requests: 0, values: 27, value_observed: true, capture_count: 9 },
  mqtt_enabled_default: false,
  home_assistant_enabled_default: false,
  http: { field_path: "/api/v1/fields/rf/compact_1605_candidate", json_path: "$.fields.rf_compact_1605_candidate" },
  fibaro: { json_path: "$.fields.rf_compact_1605_candidate.value", enabled_by_default: false },
  mqtt: {
    state_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_compact_1605_candidate/state",
    attributes_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_compact_1605_candidate/attributes",
    retain: true,
    qos: 0,
  },
};
compact1605.home_assistant = homeAssistantFor(compact1605);
fields.push(compact1605);

const compact1609 = {
  key: "rf_compact_1609_candidate",
  name: "Compact 16/09 candidate",
  model: "Compact1609Candidate",
  register: null,
  offset: null,
  destination_addresses: ["0x15"],
  category: "diagnostic_candidate",
  value_type: "signed_le24_candidate",
  unit: null,
  quality: "candidate_value",
  diagnostic: true,
  sensitive: false,
  read_only: true,
  observations: { read_requests: 0, values: 8, value_observed: true, capture_count: 3 },
  mqtt_enabled_default: false,
  home_assistant_enabled_default: false,
  http: { field_path: "/api/v1/fields/rf/compact_1609_candidate", json_path: "$.fields.rf_compact_1609_candidate" },
  fibaro: { json_path: "$.fields.rf_compact_1609_candidate.value", enabled_by_default: false },
  mqtt: {
    state_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_compact_1609_candidate/state",
    attributes_topic_template: "vaillant470f/__DEVICE_ID__/field/rf_compact_1609_candidate/attributes",
    retain: true,
    qos: 0,
  },
};
compact1609.home_assistant = homeAssistantFor(compact1609);
fields.push(compact1609);

const statePayloadSchema = {
  value: "decoded scalar, string, boolean, or null",
  unit: "engineering unit or null",
  quality: "confirmed_value | confirmed_mapping | candidate_value | unmapped_diagnostic | stale | invalid",
  source: "rf | ebus | rf+ebus",
  updated_at: "RFC 3339 UTC timestamp, or null for an offline capture without absolute time",
  age_s: "non-negative integer, or null for an offline capture",
  raw_hex: "lowercase hexadecimal data bytes; omitted for sensitive fields",
};

const output = {
  schema_version: 1,
  project: "Vaillant calorMATIC 470f passive RF/eBUS bridge",
  mode: "read_only",
  generated_from: "hackrf-470f/analysis/register-observations.csv",
  topic_root_template: "vaillant470f/__DEVICE_ID__",
  availability_topic_template: "vaillant470f/__DEVICE_ID__/status",
  state_payload_schema: statePayloadSchema,
  summary: {
    field_count: fields.length,
    mapped_register_field_count: fields.filter((field) => field.register && !field.diagnostic).length,
    unmapped_register_field_count: fields.filter((field) => field.register && field.diagnostic).length,
    rf_field_count: fields.filter((field) => !field.register).length,
    compact_rf_field_count: fields.filter((field) => field.category === "diagnostic_candidate").length,
    documented_rf_field_count: fields.filter((field) => field.category === "rf_documented").length,
    mqtt_enabled_default_count: fields.filter((field) => field.mqtt_enabled_default).length,
    home_assistant_enabled_default_count: fields.filter((field) => field.home_assistant_enabled_default).length,
    sensitive_field_count: fields.filter((field) => field.sensitive).length,
  },
  fields,
  diagnostic_events: [
    { key: "boiler_status00_request", destination: "0x08", direct_ebus: "08 B5 11 01 00" },
    { key: "b504_group_02_request", destination: "0x26", direct_ebus: "26 B5 04 01 02" },
    { key: "b504_group_03_request", destination: "0x26", direct_ebus: "26 B5 04 01 03" },
  ],
};

fs.mkdirSync(outputDirectory, { recursive: true });
fs.writeFileSync(path.join(outputDirectory, "integration-model.json"), `${JSON.stringify(output, null, 2)}\n`);

const discovery = fields
  .filter((field) => field.home_assistant_enabled_default)
  .map((field) => ({
    key: field.key,
    topic_template: field.home_assistant.discovery_topic_template,
    payload: field.home_assistant.payload,
  }));
fs.writeFileSync(path.join(outputDirectory, "home-assistant-discovery.json"), `${JSON.stringify(discovery, null, 2)}\n`);

const fibaro = {
  schema_version: 1,
  endpoint: "/data.json",
  read_only: true,
  fields: Object.fromEntries(fields.filter((field) => field.fibaro.enabled_by_default).map((field) => [field.key, {
    value: null,
    unit: field.unit,
    quality: "stale",
    updated_at: null,
  }])),
};
fs.writeFileSync(path.join(outputDirectory, "fibaro-data-example.json"), `${JSON.stringify(fibaro, null, 2)}\n`);

const cpp = [];
cpp.push("// Generated by integrations/build_integration_model.js. Do not edit.");
cpp.push("#pragma once", "", "#include <cstddef>", "#include <cstdint>", "");
cpp.push("namespace calorbridge {");
cpp.push("enum FieldFlags : std::uint8_t {");
cpp.push("  kDiagnostic = 1u << 0,");
cpp.push("  kVerifiedReply = 1u << 5,");
cpp.push("  kSensitive = 1u << 1,");
cpp.push("  kMqttDefault = 1u << 2,");
cpp.push("  kHomeAssistantDefault = 1u << 3,");
cpp.push("  kCandidate = 1u << 4,");
cpp.push("};", "");
cpp.push("struct FieldDefinition {");
cpp.push("  const char* key;");
cpp.push("  const char* model;");
cpp.push("  std::int16_t register_address;");
cpp.push("  std::uint8_t offset;");
cpp.push("  std::uint8_t flags;");
cpp.push("  const char* value_type;");
cpp.push("  const char* unit;");
cpp.push("};", "");
cpp.push("inline constexpr FieldDefinition kFieldDefinitions[] = {");
for (const field of fields) {
  let flags = 0;
  if (!field.sensitive && replyAddresses.has(`${field.register}/${field.offset}`)) flags |= 32;
  if (field.diagnostic) flags |= 1;
  if (field.sensitive) flags |= 2;
  if (field.mqtt_enabled_default) flags |= 4;
  if (field.home_assistant_enabled_default) flags |= 8;
  if (field.quality === "candidate_value") flags |= 16;
  const register = field.register ? parseInt(field.register, 16) : -1;
  const offset = field.offset ? parseInt(field.offset, 16) : 0;
  cpp.push(`  {${cppString(field.key)}, ${cppString(field.model)}, ${register}, ${offset}, ${flags}, ${cppString(field.value_type)}, ${cppString(field.unit)}},`);
}
cpp.push("};");
cpp.push("inline constexpr std::size_t kFieldDefinitionCount = sizeof(kFieldDefinitions) / sizeof(kFieldDefinitions[0]);");
cpp.push("}  // namespace calorbridge", "");
fs.writeFileSync(path.join(outputDirectory, "integration_fields.h"), `${cpp.join("\n")}\n`);

writeCsv(
  path.join(outputDirectory, "field-map.csv"),
  [
    "key", "name", "register", "offset", "category", "value_type", "unit", "quality",
    "diagnostic", "sensitive", "value_observed", "mqtt_enabled_default",
    "home_assistant_enabled_default", "mqtt_state_topic_template", "http_field_path", "fibaro_json_path",
  ],
  fields.map((field) => ({
    key: field.key,
    name: field.name,
    register: field.register,
    offset: field.offset,
    category: field.category,
    value_type: field.value_type,
    unit: field.unit,
    quality: field.quality,
    diagnostic: field.diagnostic,
    sensitive: field.sensitive,
    value_observed: field.observations.value_observed,
    mqtt_enabled_default: field.mqtt_enabled_default,
    home_assistant_enabled_default: field.home_assistant_enabled_default,
    mqtt_state_topic_template: field.mqtt.state_topic_template,
    http_field_path: field.http.field_path,
    fibaro_json_path: field.fibaro.json_path,
  })),
);

process.stdout.write(`${JSON.stringify(output.summary, null, 2)}\n`);
