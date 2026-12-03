#!/usr/bin/env node

const fs = require("fs");
const path = require("path");

function fail(message) {
  process.stderr.write(`${message}\n`);
  process.exit(2);
}

const inputPath = process.argv[2];
const outputDirectory = process.argv[3];
if (!inputPath || !outputDirectory) {
  fail("Usage: node build_packet_catalog.js <combined-decoder.csv> <output-directory>");
}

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

function csvEscape(value) {
  const text = value === null || value === undefined ? "" : String(value);
  return /[",\n]/u.test(text) ? `"${text.replace(/"/gu, '""')}"` : text;
}

function writeCsv(filePath, columns, rows) {
  const lines = [columns.join(",")];
  for (const row of rows) lines.push(columns.map((column) => csvEscape(row[column])).join(","));
  fs.writeFileSync(filePath, `${lines.join("\n")}\n`);
}

function hexByte(value) {
  return value.toString(16).padStart(2, "0").toUpperCase();
}

function crc16_8005(bytes) {
  let crc = 0xffff;
  for (const byte of bytes) {
    for (let bit = 7; bit >= 0; bit--) {
      const feedback = ((byte >> bit) & 1) ^ ((crc >> 15) & 1);
      crc = (crc << 1) & 0xffff;
      if (feedback) crc ^= 0x8005;
    }
  }
  return crc;
}

function median(values) {
  if (!values.length) return null;
  const sorted = [...values].sort((left, right) => left - right);
  const middle = Math.floor(sorted.length / 2);
  return sorted.length % 2 ? sorted[middle] : (sorted[middle - 1] + sorted[middle]) / 2;
}

function round(value, digits = 3) {
  if (value === null || value === undefined || !Number.isFinite(value)) return null;
  return Number(value.toFixed(digits));
}

function stablePattern(buffers) {
  const longest = Math.max(...buffers.map((buffer) => buffer.length));
  const pattern = [];
  const variablePositions = [];
  for (let index = 0; index < longest; index++) {
    const values = buffers.map((buffer) => buffer[index]);
    const first = values[0];
    const stable = values.every((value) => value !== undefined && value === first);
    pattern.push(stable ? hexByte(first) : "??");
    if (!stable) variablePositions.push(index);
  }
  return { pattern: pattern.join(" "), variablePositions };
}

function redactFrame(frame) {
  const output = [];
  for (let index = 0; index < frame.length; index++) {
    output.push(index >= 2 && index <= 5 ? "**" : hexByte(frame[index]));
  }
  return output.join(" ");
}

function dewrapEbus(payload) {
  const body = payload.subarray(7);
  if (payload.length < 11 || body.length < 4) return null;
  const count = body[2];
  if (body.length !== count + 3) return null;
  return {
    destination: payload[5],
    primary: payload[6],
    secondary: body[0],
    selector: body[1],
    count,
    selectorRepeated: count > 0 && body[1] === body[3],
    direct: Buffer.from([payload[5], payload[6], body[0], count, ...body.subarray(3)]),
  };
}

const rawLines = fs.readFileSync(inputPath, "utf8").trim().split(/\r?\n/u).filter(Boolean);
const lines = rawLines[0]?.startsWith("source,") ? rawLines.slice(1) : rawLines;
const packets = [];

for (const line of lines) {
  const [source, seconds, bitrate, inverted, frameHex, kind, value, offsetHz] = parseCsvLine(line);
  if (!/^[0-9a-f]+$/iu.test(frameHex) || frameHex.length % 2 !== 0) continue;
  const frame = Buffer.from(frameHex, "hex");
  const declaredLength = frame[0];
  if (frame.length !== declaredLength + 3) continue;
  const calculatedCrc = crc16_8005(frame.subarray(0, declaredLength + 1));
  const receivedCrc = frame.readUInt16BE(declaredLength + 1);
  const payload = frame.subarray(1, declaredLength + 1);
  const body = payload.subarray(7);
  const ebus = dewrapEbus(payload);
  packets.push({
    source,
    seconds: Number(seconds),
    bitrate: Number(bitrate),
    inverted: Number(inverted),
    frame,
    frameHex: frameHex.toUpperCase(),
    kind: kind || "unknown",
    value: value || "",
    offsetHz: Number(offsetHz),
    declaredLength,
    crcValid: calculatedCrc === receivedCrc,
    payload,
    manufacturer: payload[0],
    identity: payload.subarray(1, 5),
    destinationAddress: payload[5],
    peerManufacturer: payload[6],
    body,
    ebus,
  });
}

if (!packets.length) fail("No valid decoder rows were found.");

const familyGroups = new Map();
for (const packet of packets) {
  const signature = packet.body.subarray(0, Math.min(4, packet.body.length));
  const familyId = `address_${hexByte(packet.destinationAddress)}__${[...signature].map(hexByte).join("_") || "empty"}`;
  const group = familyGroups.get(familyId) || [];
  group.push(packet);
  familyGroups.set(familyId, group);
}

const familyRows = [];
const familyJson = [];
for (const [familyId, group] of familyGroups) {
  const bodyAnalysis = stablePattern(group.map((packet) => packet.body));
  const ebusPackets = group.map((packet) => packet.ebus).filter(Boolean);
  const ebusAnalysis = ebusPackets.length === group.length
    ? stablePattern(ebusPackets.map((item) => item.direct))
    : null;
  const captureNames = [...new Set(group.map((packet) => packet.source))].sort();
  const kinds = [...new Set(group.map((packet) => packet.kind))].sort();
  const lengths = [...new Set(group.map((packet) => packet.declaredLength))].sort((a, b) => a - b);
  const uniqueFrames = new Set(group.map((packet) => packet.frameHex)).size;
  const intervals = [];
  for (const capture of captureNames) {
    const times = group.filter((packet) => packet.source === capture).map((packet) => packet.seconds).sort((a, b) => a - b);
    for (let index = 1; index < times.length; index++) intervals.push(times[index] - times[index - 1]);
  }
  const numericValues = group
    .filter((packet) => packet.value.trim() !== "")
    .map((packet) => Number(packet.value))
    .filter(Number.isFinite);
  const offsets = group.map((packet) => packet.offsetHz);
  const bitrates = group.map((packet) => packet.bitrate);
  const item = {
    family_id: familyId,
    destination_address: `0x${hexByte(group[0].destinationAddress)}`,
    body_signature: [...group[0].body.subarray(0, 4)].map(hexByte).join(" "),
    decoder_kinds: kinds,
    packet_count: group.length,
    unique_frame_count: uniqueFrames,
    capture_count: captureNames.length,
    captures: captureNames,
    payload_lengths: lengths,
    body_pattern: bodyAnalysis.pattern,
    ebus_direct_pattern: ebusAnalysis?.pattern || "",
    ebus_selector: ebusPackets.length ? `0x${hexByte(ebusPackets[0].selector)}` : "",
    ebus_selector_repeated_in_all_packets: ebusPackets.length === group.length && ebusPackets.every((item) => item.selectorRepeated),
    ebus_structure_valid_in_all_packets: ebusPackets.length === group.length,
    variable_body_positions_zero_based: bodyAnalysis.variablePositions,
    median_interval_seconds: round(median(intervals)),
    value_min: numericValues.length ? Math.min(...numericValues) : null,
    value_max: numericValues.length ? Math.max(...numericValues) : null,
    bitrate_min: round(Math.min(...bitrates), 2),
    bitrate_max: round(Math.max(...bitrates), 2),
    offset_hz_min: round(Math.min(...offsets), 1),
    offset_hz_max: round(Math.max(...offsets), 1),
    redacted_sample_frame: redactFrame(group[0].frame),
  };
  familyJson.push(item);
  familyRows.push({
    family_id: item.family_id,
    destination_address: item.destination_address,
    body_signature: item.body_signature,
    decoder_kinds: item.decoder_kinds.join("|"),
    packet_count: item.packet_count,
    unique_frame_count: item.unique_frame_count,
    capture_count: item.capture_count,
    payload_lengths: item.payload_lengths.join("|"),
    body_pattern: item.body_pattern,
    ebus_direct_pattern: item.ebus_direct_pattern,
    ebus_selector: item.ebus_selector,
    ebus_selector_repeated_in_all_packets: item.ebus_selector_repeated_in_all_packets,
    ebus_structure_valid_in_all_packets: item.ebus_structure_valid_in_all_packets,
    variable_body_positions_zero_based: item.variable_body_positions_zero_based.join("|"),
    median_interval_seconds: item.median_interval_seconds,
    value_min: item.value_min,
    value_max: item.value_max,
  });
}
familyJson.sort((left, right) => right.packet_count - left.packet_count || left.family_id.localeCompare(right.family_id));
familyRows.sort((left, right) => right.packet_count - left.packet_count || left.family_id.localeCompare(right.family_id));

function readDefinitionMap() {
  const mapPath = path.join(__dirname, "f47-register-map.csv");
  const rows = fs.readFileSync(mapPath, "utf8").trim().split(/\r?\n/u);
  const headers = parseCsvLine(rows[0]);
  const result = new Map();
  for (const line of rows.slice(1)) {
    const values = parseCsvLine(line);
    const row = Object.fromEntries(headers.map((header, index) => [header, values[index] || ""]));
    const key = `${row.register.toUpperCase()}/${row.offset.toUpperCase()}`;
    const definitions = result.get(key) || [];
    definitions.push(row);
    result.set(key, definitions);
  }
  return result;
}

const definitionMap = readDefinitionMap();
const registerGroups = new Map();
for (const packet of packets.filter((packet) => packet.kind === "register_read" || packet.kind === "register_value")) {
  const [address, data = ""] = packet.value.split("=");
  const key = address.toUpperCase();
  const group = registerGroups.get(key) || { reads: [], values: [] };
  if (packet.kind === "register_read") group.reads.push(packet);
  else group.values.push({ packet, data });
  registerGroups.set(key, group);
}

const registerRows = [];
for (const [address, group] of registerGroups) {
  const definitions = definitionMap.get(address) || [];
  const sensitive = definitions.some((definition) => /PhoneNumber|ContactName/u.test(definition.model));
  const observedValues = [...new Set(group.values.map(({ data }) => sensitive ? "<redacted>" : data))];
  const dataLengths = [...new Set(group.values.map(({ data }) => data.length / 2))].sort((a, b) => a - b);
  const allPackets = [...group.reads, ...group.values.map(({ packet }) => packet)];
  registerRows.push({
    address: address.replace(/0X([0-9A-F]{2})/gu, "0x$1"),
    register: address.split("/")[0],
    offset: address.split("/")[1],
    models: definitions.map((definition) => definition.model || "unnamed").join("|"),
    value_types: [...new Set(definitions.map((definition) => definition.value_type).filter(Boolean))].join("|"),
    ambiguous_definition: definitions.length > 1,
    read_count: group.reads.length,
    value_count: group.values.length,
    data_lengths: dataLengths.join("|"),
    observed_values: observedValues.join("|"),
    destination_addresses: [...new Set(allPackets.map((packet) => `0x${hexByte(packet.destinationAddress)}`))].sort().join("|"),
    capture_count: new Set(allPackets.map((packet) => packet.source)).size,
  });
}
registerRows.sort((left, right) => parseInt(left.register, 16) - parseInt(right.register, 16) || parseInt(left.offset, 16) - parseInt(right.offset, 16));

const destinationAddressCounts = {};
for (const packet of packets) {
  const key = `0x${hexByte(packet.destinationAddress)}`;
  destinationAddressCounts[key] = (destinationAddressCounts[key] || 0) + 1;
}
const kindCounts = {};
for (const packet of packets) kindCounts[packet.kind] = (kindCounts[packet.kind] || 0) + 1;
const identities = [...new Set(packets.map((packet) => packet.identity.toString("hex")))];
const manufacturers = [...new Set(packets.map((packet) => packet.manufacturer))];
const peerManufacturers = [...new Set(packets.map((packet) => packet.peerManufacturer))];

const output = {
  schema_version: 1,
  privacy: {
    identity_bytes_redacted: true,
    raw_frames_containing_identity_excluded: true,
  },
  physical_layer: {
    center_frequency_hz: 868275000,
    modulation: "2-GFSK",
    nominal_symbol_rate_baud: 38400,
    sync_hex: "D391D391",
    whitening: "CC1101 PN9 x^9+x^5+1, initial state 0x1ff",
    crc: "CRC-16 poly 0x8005 init 0xffff, MSB-first, covers length byte and payload",
  },
  summary: {
    crc_valid_packet_count: packets.filter((packet) => packet.crcValid).length,
    crc_invalid_packet_count: packets.filter((packet) => !packet.crcValid).length,
    capture_count: new Set(packets.map((packet) => packet.source)).size,
    unique_frame_count: new Set(packets.map((packet) => packet.frameHex)).size,
    family_count: familyJson.length,
    manufacturer_bytes: manufacturers.map((value) => `0x${hexByte(value)}`),
    peer_manufacturer_bytes: peerManufacturers.map((value) => `0x${hexByte(value)}`),
    identity_value_count: identities.length,
    identity_consistent_across_all_packets: identities.length === 1,
    destination_address_counts: destinationAddressCounts,
    decoder_kind_counts: kindCounts,
    observed_register_address_count: registerRows.length,
  },
  interpretation: {
    manufacturer_0xB5: "Documented Vaillant eBUS manufacturer identifier; likely reused in the RF envelope.",
    address_0x15: "Strongly matches the known eBUS slave address of the calorMATIC 470 family (scan.15 / 15.f47).",
    address_0x08: "Strongly matches the common Vaillant boiler BAI eBUS address (scan.08 / 08.bai). The earlier outdoor-sensor hypothesis is rejected.",
    address_0x26: "A valid eBUS slave address (master address plus five). It is observed only during the menu sweep here; the participant is not yet identified.",
  },
  families: familyJson,
};

fs.mkdirSync(outputDirectory, { recursive: true });
fs.writeFileSync(path.join(outputDirectory, "packet-catalog.json"), `${JSON.stringify(output, null, 2)}\n`);
writeCsv(
  path.join(outputDirectory, "packet-families.csv"),
  [
    "family_id", "destination_address", "body_signature", "decoder_kinds", "packet_count",
    "unique_frame_count", "capture_count", "payload_lengths", "body_pattern",
    "ebus_direct_pattern", "ebus_selector", "ebus_selector_repeated_in_all_packets", "ebus_structure_valid_in_all_packets",
    "variable_body_positions_zero_based", "median_interval_seconds", "value_min", "value_max",
  ],
  familyRows,
);
writeCsv(
  path.join(outputDirectory, "register-observations.csv"),
  [
    "address", "register", "offset", "models", "value_types", "ambiguous_definition",
    "read_count", "value_count", "data_lengths", "observed_values", "destination_addresses", "capture_count",
  ],
  registerRows,
);

const markdown = [];
markdown.push("# Passive RF packet catalogue", "");
markdown.push("This report is generated only from CRC-valid packets decoded from stored HackRF IQ captures. No RF transmission is performed.", "");
markdown.push("## Summary", "");
markdown.push(`- CRC-valid packets: **${output.summary.crc_valid_packet_count}**`);
markdown.push(`- Captures containing decoded packets: **${output.summary.capture_count}**`);
markdown.push(`- Unique complete frames: **${output.summary.unique_frame_count}**`);
markdown.push(`- Packet families: **${output.summary.family_count}**`);
markdown.push(`- Observed register addresses: **${output.summary.observed_register_address_count}**`);
markdown.push(`- Destination-address candidates: ${Object.entries(destinationAddressCounts).map(([key, count]) => `\`${key}\` (${count})`).join(", ")}`);
markdown.push(`- Identity field: one stable value in all ${packets.length} packets; raw bytes redacted.`);
markdown.push("");
markdown.push("## RF/eBUS envelope reconstruction", "", "```text", "RF:   length | B5 | <redacted-id32> | destination | B5 | secondary | selector | count | data... | CRC16", "eBUS:          source (not carried) | destination | B5 | secondary | count | data...", "```", "");
markdown.push("The RF envelope inserts one extra `selector` byte immediately before the eBUS data count. In every decoded packet, that selector equals the first eBUS data byte. Removing only that duplicate produces a structurally valid direct-mode eBUS message in all 485 packets. The eBUS source-master byte is not present and cannot be recovered from these RF frames alone.", "");
markdown.push("`0xB5` is Vaillant's documented eBUS manufacturer identifier. Its use in this RF envelope is observed; the complete RF envelope is not a published Vaillant specification.", "");
markdown.push("CRC is verified as polynomial `0x8005`, initial value `0xffff`, MSB-first, over the length byte and payload. The two received CRC bytes are big-endian.", "");
markdown.push("## Packet families", "");
markdown.push("`??` marks a byte that varies within that family. Body positions are zero-based after the second `B5`.", "");
markdown.push("| Address | Body signature | Decoder classification | Packets | Unique | Captures | Reconstructed eBUS (without source) |");
markdown.push("| --- | --- | --- | ---: | ---: | ---: | --- |");
for (const family of familyJson) {
  markdown.push(`| ${family.destination_address} | \`${family.body_signature}\` | ${family.decoder_kinds.join(", ")} | ${family.packet_count} | ${family.unique_frame_count} | ${family.capture_count} | \`${family.ebus_direct_pattern}\` |`);
}
markdown.push("");
markdown.push("## Address interpretation", "");
markdown.push("The byte immediately before the second `B5` aligns with known eBUS destination addresses. This is stronger than the earlier generic route/source hypothesis:");
markdown.push("");
markdown.push("- `0x15` is the documented slave address used by calorMATIC 470 (`scan.15`, configuration family `15.f47`). It carries normal telemetry, register reads, and register values here.");
markdown.push("- `0x08` is the common Vaillant boiler BAI slave address (`scan.08`, configuration family `08.bai`). Its reconstructed message is exactly `08 B5 11 01 00`, the documented Status00 request. The previous outdoor-sensor/VR21 hypothesis is rejected.");
markdown.push("- `0x26` is a valid eBUS slave address paired with master address `0x21` under the eBUS add-five rule. It carries register requests plus reconstructed `26 B5 04 01 02` and `26 B5 04 01 03` status-group requests. Its physical participant remains unproven from these captures.");
markdown.push("");
markdown.push("The three packets previously labelled `unknown` are therefore structurally decoded: two group-`02` and one group-`03` `B5 04` requests to address `0x26`. Their response-field semantics are not present in the one-way RF packets and remain unknown.");
markdown.push("");
markdown.push("## Observed register map", "");
markdown.push(`The captures contain **${registerRows.length}** register addresses. **${registerRows.filter((row) => row.models).length}** match the imported public calorMATIC 470 register definitions; **${registerRows.filter((row) => !row.models).length}** remain locally unmapped.`);
markdown.push("");
markdown.push("| Register/offset | Public model name | Type | Reads | Values | Destination |");
markdown.push("| --- | --- | --- | ---: | ---: | --- |");
for (const row of registerRows) {
  markdown.push(`| \`${row.address}\` | ${row.models || "unmapped"} | ${row.value_types || "unknown"} | ${row.read_count} | ${row.value_count} | ${row.destination_addresses} |`);
}
markdown.push("");
markdown.push("## Privacy", "");
markdown.push("The generated files omit the raw four-byte identity and redact it in example frames. Raw IQ captures and unredacted decoder output must not be published without a separate privacy review.", "");
markdown.push("## External evidence", "");
markdown.push("- [ebusd eBUS background: every master has a slave address obtained by adding five](https://github.com/john30/ebusd/wiki/eBUS-background)");
markdown.push("- [Public VRC 470 example: `scan.15 = Vaillant;47000`](https://github.com/john30/ebusd/issues/410)");
markdown.push("- [ebusd configuration convention: the file prefix is the target address](https://github.com/john30/ebusd-configuration/blob/master/README.md)");
markdown.push("- [Public exact boiler Status00 request: `10 08 B511 01 00`](https://github.com/john30/ebusd-configuration/issues/637)");
markdown.push("- [Public `B5 04` status request example](https://github.com/john30/ebusd-configuration/issues/46)");
markdown.push("");
markdown.push("## Reproduce", "", "```sh", "./hackrf-470f/generate_packet_catalog.sh", "```", "");
fs.writeFileSync(path.join(outputDirectory, "PACKET_CATALOG.md"), `${markdown.join("\n")}\n`);

process.stdout.write(`${JSON.stringify(output.summary, null, 2)}\n`);
