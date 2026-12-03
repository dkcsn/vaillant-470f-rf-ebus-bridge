#!/usr/bin/env node

const fs = require("fs");
const path = require("path");

function parseCsvLine(line) {
  const fields = [];
  let field = "";
  let quoted = false;
  for (let index = 0; index < line.length; index++) {
    const character = line[index];
    if (quoted) {
      if (character === '"' && line[index + 1] === '"') {
        field += '"';
        index++;
      } else if (character === '"') {
        quoted = false;
      } else {
        field += character;
      }
    } else if (character === '"') {
      quoted = true;
    } else if (character === ",") {
      fields.push(field);
      field = "";
    } else {
      field += character;
    }
  }
  fields.push(field);
  return fields;
}

function readCsv(filePath) {
  const lines = fs.readFileSync(filePath, "utf8").trim().split(/\r?\n/u);
  const headers = parseCsvLine(lines[0]);
  return lines.slice(1).map((line) =>
    Object.fromEntries(headers.map((header, index) => [header, parseCsvLine(line)[index] || ""])),
  );
}

function normalizeHex(value) {
  return `0x${parseInt(value, 16).toString(16).padStart(2, "0").toUpperCase()}`;
}

function namespaceFor(sourceFile) {
  const namespaces = {
    "15.f47.tsp": "f47",
    "timerhc_inc.tsp": "schedule_heating",
    "timerhwc_inc.tsp": "schedule_hot_water",
    "timercc_inc.tsp": "schedule_circulation",
    "yield3d43_inc.tsp": "yield",
  };
  return namespaces[sourceFile] || sourceFile.replace(/\W+/gu, "_");
}

function categoryFor(row) {
  const model = row.model || "";
  if (row.value_type === "timer") return "schedule";
  if (row.source_file === "yield3d43_inc.tsp") return "energy_yield";
  if (/^(Hc2|VR81ActiveForHc2)/u.test(model)) return "heating_circuit_2";
  if (/^(Hc1|ActualRoomTempDesiredHc1|DisplayedHc1)/u.test(model)) return "heating_circuit_1";
  if (/^(Hwc|DisplayedHwc|BMUB51101Hwc|B51000M9|B51000M10|B51000TempDesiredLoadingPump|Legio)/u.test(model)) {
    return "domestic_hot_water";
  }
  if (/^(RoomTemp|OutsideTemp|DisplayedRoomTemp|BMUFlowTemp|VF1|ADCValueTemp)/u.test(model)) {
    return "temperature_sensors";
  }
  if (/^(ActualWeekday|Date|Time|StatusDcf|DcfIsValid|SummerWinter|ClockSwitch)/u.test(model)) {
    return "clock_calendar";
  }
  if (/(Detected|HydraulicMap|HydraulicSwitch|V430PluggedIn)/u.test(model)) return "system_topology";
  if (/^(B51000|BMUB51101|EnermanState)/u.test(model)) return "boiler_telemetry";
  if (/(Pump|Frost|Eeprom|FactoryTest|Chimney|Monitor|InstallAssistant|TestVar)/u.test(model)) {
    return "diagnostics_control";
  }
  if (/(Name|Phone|Maintenance|Lcd|Language|Country|KeyCode|OpModeEffect)/u.test(model)) {
    return "device_configuration";
  }
  return "system_configuration";
}

function expectedLength(row) {
  const fixedLengths = {
    bday: 1,
    UCH: 1,
    yesno: 1,
    onoff: 1,
    temp1: 1,
    calibrations: 1,
    calibration: 1,
    calibration1: 1,
    minutes0: 1,
    hours: 1,
    temps: 1,
    D1C: 1,
    hwcmode7: 1,
    date: 3,
    time: 3,
    temp: 2,
    tempsensor: 3,
    curve: 2,
    UIN: 2,
    hcname: 11,
    timer: 7,
    HEX: 8,
  };
  if (row.value_type === "STR") return row.model === "ContactName" || row.model === "PhoneNumber" ? 13 : null;
  return fixedLengths[row.value_type] ?? null;
}

function visibilityFor(row) {
  const dashboardModels = new Set([
    "RoomTemp",
    "OutsideTemp",
    "DisplayedRoomTemp",
    "DisplayedHc1RoomTempDesired",
    "ActualRoomTempDesiredHc1",
    "Hc1OPMode",
    "Hc1DayTemp",
    "Hc1NightTemp",
    "Hc1ActualFlowTempDesired",
    "Hc1Pump",
    "HwcTempDesired",
    "HwcActualTempDesired",
    "DisplayedHwcStorageTemp",
    "BMUB51101HwcState",
    "BMUB51101BoilerFlowTemp",
    "BMUB51101ErrorStatus",
    "EnermanState",
  ]);
  return dashboardModels.has(row.model) ? "dashboard" : "all_values";
}

const root = __dirname;
const mapRows = readCsv(path.join(root, "f47-register-map.csv"));
const observationRows = readCsv(path.join(root, "rf-register-observations.csv"));

const observationsByKey = new Map();
for (const observation of observationRows) {
  const key = `${normalizeHex(observation.register)}/${normalizeHex(observation.offset)}`;
  const list = observationsByKey.get(key) || [];
  list.push({
    operation: observation.operation,
    data_length: Number(observation.data_length),
    data_hex: observation.data_hex,
    ascii: observation.ascii,
    count: Number(observation.count),
    files: observation.files ? observation.files.split("|") : [],
  });
  observationsByKey.set(key, list);
}

const mapKeyCounts = new Map();
for (const row of mapRows) {
  const key = `${normalizeHex(row.register)}/${normalizeHex(row.offset)}`;
  mapKeyCounts.set(key, (mapKeyCounts.get(key) || 0) + 1);
}

const fields = mapRows.map((row) => {
  const register = normalizeHex(row.register);
  const offset = normalizeHex(row.offset);
  const key = `${register}/${offset}`;
  const observations = observationsByKey.get(key) || [];
  const hasValue = observations.some((observation) => observation.operation === "value");
  const hasRead = observations.some((observation) => observation.operation === "read_request");
  const ambiguousAddress = (mapKeyCounts.get(key) || 0) > 1;
  let observationStatus = "not_observed";
  if (hasValue) observationStatus = ambiguousAddress ? "observed_ambiguous" : "value_observed";
  else if (hasRead) observationStatus = ambiguousAddress ? "requested_ambiguous" : "read_requested";

  const namespace = namespaceFor(row.source_file);
  return {
    id: `${namespace}:${register}/${offset}:${row.model || "unnamed"}`,
    namespace,
    source_file: row.source_file,
    register,
    offset,
    model: row.model || null,
    category: categoryFor(row),
    value_type: row.value_type || null,
    expected_length: expectedLength(row),
    access: row.access || null,
    description: row.description,
    visibility: visibilityFor(row),
    observation_status: observationStatus,
    ambiguous_address: ambiguousAddress,
    installation_hint: /^(Hc2|VR81ActiveForHc2)/u.test(row.model || "")
      ? "not_present_in_observed_controller_ui"
      : null,
    observations,
  };
});

const knownKeys = new Set(mapRows.map((row) => `${normalizeHex(row.register)}/${normalizeHex(row.offset)}`));
for (const [key, observations] of observationsByKey) {
  if (knownKeys.has(key)) continue;
  const [register, offset] = key.split("/");
  fields.push({
    id: `rf_unknown:${key}`,
    namespace: "rf_unknown",
    source_file: null,
    register,
    offset,
    model: null,
    category: "unknown_rf",
    value_type: null,
    expected_length: null,
    access: null,
    description: "Observed on RF but not present in the imported F47 register map.",
    visibility: "all_values",
    observation_status: observations.some((observation) => observation.operation === "value")
      ? "value_observed"
      : "read_requested",
    ambiguous_address: false,
    installation_hint: null,
    observations,
  });
}

fields.push(
  {
    id: "rf_compact:1605_candidate",
    namespace: "rf_compact",
    source_file: null,
    register: null,
    offset: null,
    model: "Compact1605Candidate",
    category: "diagnostic_candidate",
    value_type: "signed_le24_candidate",
    expected_length: 3,
    access: "passive_rf",
    description: "Compact RF family 16 05 04 05. The former outside-temperature interpretation was rejected by live comparison.",
    visibility: "all_values",
    observation_status: "candidate_value_observed",
    ambiguous_address: false,
    installation_hint: null,
    observations: [],
  },
  {
    id: "rf_compact:1609_candidate",
    namespace: "rf_compact",
    source_file: null,
    register: null,
    offset: null,
    model: "Compact1609Candidate",
    category: "diagnostic_candidate",
    value_type: "signed_le24_candidate",
    expected_length: 3,
    access: "passive_rf",
    description: "Compact family 16 09 04 09; the former setpoint interpretation was rejected and the value remains unitless.",
    visibility: "all_values",
    observation_status: "candidate_value_observed",
    ambiguous_address: false,
    installation_hint: null,
    observations: [],
  },
);

const countBy = (property) =>
  Object.fromEntries(
    [...fields.reduce((counts, field) => {
      const key = field[property] ?? "null";
      counts.set(key, (counts.get(key) || 0) + 1);
      return counts;
    }, new Map())].sort((left, right) => right[1] - left[1] || left[0].localeCompare(right[0])),
  );

const output = {
  schema_version: 1,
  generated_from: ["f47-register-map.csv", "rf-register-observations.csv"],
  summary: {
    imported_definition_count: mapRows.length,
    total_catalog_count: fields.length,
    unique_register_offset_count: new Set(mapRows.map((row) => `${row.register}/${row.offset}`)).size,
    ambiguous_register_offset_count: [...mapKeyCounts.values()].filter((count) => count > 1).length,
    by_category: countBy("category"),
    by_observation_status: countBy("observation_status"),
    by_value_type: countBy("value_type"),
  },
  fields,
};

process.stdout.write(`${JSON.stringify(output, null, 2)}\n`);
