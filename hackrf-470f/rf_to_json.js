#!/usr/bin/env node

const fs = require("fs");
const path = require("path");
const readline = require("readline");

process.stdout.on("error", (error) => {
  if (error.code === "EPIPE") process.exit(0);
  throw error;
});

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

function signed8(value) {
  return value & 0x80 ? value - 0x100 : value;
}

function signed16le(bytes) {
  const value = bytes[0] | (bytes[1] << 8);
  return value & 0x8000 ? value - 0x10000 : value;
}

function unsigned16le(bytes) {
  return bytes[0] | (bytes[1] << 8);
}

function decodeValue(type, bytes) {
  if (!bytes.length) return { value: null };
  switch (type) {
    case "UCH":
    case "sensor":
    case "minutes0":
    case "days":
      return { value: bytes[0] };
    case "yesno":
    case "onoff":
      return { value: bytes[0] !== 0, numeric: bytes[0] };
    case "temp1":
      return { value: bytes[0] / 2, unit: "°C" };
    case "temp":
      if (bytes.length >= 2)
        return { value: signed16le(bytes) / 16, unit: "°C" };
      break;
    case "tempsensor":
      if (bytes.length >= 3)
        return {
          value: signed16le(bytes) / 16,
          unit: "°C",
          sensor_state: bytes[2],
        };
      break;
    case "calibrations":
      return { value: signed8(bytes[0]) / 2, unit: "K" };
    case "curve":
      if (bytes.length >= 2)
        return { value: unsigned16le(bytes) / 100 };
      break;
    case "date":
      if (bytes.length >= 3)
        return {
          value: `${String(bytes[0]).padStart(2, "0")}.${String(bytes[1]).padStart(2, "0")}.${String(2000 + bytes[2])}`,
        };
      break;
    case "time":
      if (bytes.length >= 3)
        return {
          value: `${String(bytes[2]).padStart(2, "0")}:${String(bytes[1]).padStart(2, "0")}:${String(bytes[0]).padStart(2, "0")}`,
        };
      break;
    case "hcname":
    case "STR":
      return {
        value: Buffer.from(bytes)
          .toString("latin1")
          .replace(/\0+$/u, "")
          .trimEnd(),
      };
  }
  return { value: null };
}

const mapPath = path.join(__dirname, "f47-register-map.csv");
const mapLines = fs.readFileSync(mapPath, "utf8").trim().split(/\r?\n/u);
const registerMap = new Map();
const normalizeHex = (value) =>
  `0x${parseInt(value, 16).toString(16).padStart(2, "0").toUpperCase()}`;
for (const line of mapLines.slice(1)) {
  const [sourceFile, register, offset, model, valueType, access, description] =
    parseCsvLine(line);
  const normalizedRegister = normalizeHex(register);
  // B509 registers use a distinct command from timer and yield tables.
  if (sourceFile !== "15.f47.tsp") continue;
  const normalizedOffset = normalizeHex(offset);
  const key = `${normalizedRegister}/${normalizedOffset}`;
  const definitions = registerMap.get(key) || [];
  definitions.push({
    source_file: sourceFile,
    register: normalizedRegister,
    offset: normalizedOffset,
    model,
    value_type: valueType,
    access,
    description,
  });
  registerMap.set(key, definitions);
}

function applyRegisterDefinition(result, key, paired = false) {
  const definitions = paired || result.rf_ebus_envelope?.destination_address === "0x15"
    ? registerMap.get(key) || [] : [];
  if (definitions.length === 1) {
    Object.assign(result, definitions[0]);
    return true;
  }

  const [register, offset] = key.split("/");
  result.register = register;
  result.offset = offset;
  if (definitions.length > 1) {
    result.ambiguous = true;
    result.candidates = definitions.map((definition) => ({
      source_file: definition.source_file,
      model: definition.model,
      value_type: definition.value_type,
      access: definition.access,
      description: definition.description,
    }));
  }
  return false;
}

// A B509/29 response echoes the requested register and offset. A matching
// request also establishes which peer and which captured session it belongs to.
const verifiedReplies = new Set(require("./verified-reply-addresses.json"));
let lookup;
function classifyRegisterReply(frame, seconds) {
  if (lookup && (seconds < lookup.seconds || seconds - lookup.seconds > 0.200)) lookup = null;
  if (frame.length < 13 || frame.length !== frame[0] + 3 || frame[1] !== 0xb5 ||
      frame[7] !== 0xb5 || frame[8] !== 9 || frame[9] !== 0x29 || frame[0] !== 10 + frame[10]) return false;
  const prefix = frame.toString("hex", 2, 5);
  if (frame[6] === 0x15 && frame[5] !== 0x15 && frame[10] === 3 && frame[11] === 0x29) {
    lookup = { seconds, prefix, peer: frame[5], reg: frame[12], offset: frame[13] };
    return false;
  }
  if (frame[5] !== 0x15 || frame[10] < 3) return false;
  if (lookup) {
    if (lookup.used || frame[6] !== lookup.peer || prefix !== lookup.prefix ||
        frame[11] !== lookup.reg || frame[12] !== lookup.offset) return false;
    lookup.used = true;
    return "paired_register_reply";
  }
  if ([0x08, 0x15, 0x26, 0xfe, 0xff].includes(frame[6])) return false;
  const address = [frame[11], frame[12]].map(b => normalizeHex(b.toString(16))).join("/");
  return verifiedReplies.has(address) && "standalone_register_reply";
}

const input = readline.createInterface({ input: process.stdin });
input.on("line", (line) => {
  if (!line || line.startsWith("seconds,")) return;
  const [seconds, bitrate, inverted, frame, kind, encodedValue, offsetHz] =
    line.split(",");
  const result = {
    seconds: Number(seconds),
    bitrate: Number(bitrate),
    frame,
    rf_offset_hz: Number(offsetHz),
    kind: kind || "unknown",
  };

  const frameBytes = /^[0-9a-f]+$/iu.test(frame || "") ? Buffer.from(frame, "hex") : Buffer.alloc(0);
  if (frameBytes.length >= 12) {
    const declaredLength = frameBytes[0];
    const payload = frameBytes.subarray(1, declaredLength + 1);
    const body = payload.subarray(7);
    if (payload.length >= 11 && body.length >= 4) {
      const count = body[2];
      const structurallyValid = body.length === count + 3;
      const selectorRepeated = count > 0 && body[1] === body[3];
      const direct = Buffer.from([
        payload[5],
        payload[6],
        body[0],
        count,
        ...body.subarray(3),
      ]);
      result.rf_ebus_envelope = {
        source_address: normalizeHex(payload[4].toString(16)),
        destination_address: normalizeHex(payload[5].toString(16)),
        primary_command: normalizeHex(payload[6].toString(16)),
        secondary_command: normalizeHex(body[0].toString(16)),
        selector: normalizeHex(body[1].toString(16)),
        data_count: count,
        selector_repeated_as_first_data_byte: selectorRepeated,
        structurally_valid: structurallyValid,
        direct_ebus_without_source_hex: direct.toString("hex").toUpperCase(),
      };
    }
  }

  const replyKind = classifyRegisterReply(frameBytes, result.seconds);
  if (replyKind) {
    const key = [frameBytes[11], frameBytes[12]].map(b => normalizeHex(b.toString(16))).join("/");
    const bytes = frameBytes.subarray(13, -2);
    result.kind = replyKind;
    if (applyRegisterDefinition(result, key, true)) {
      result.raw_hex = bytes.toString("hex").toUpperCase();
      const type = result.value_type;
      if ((type === "UCH" && bytes.length === 1 && bytes[0] !== 255) ||
          ((type === "yesno" || type === "onoff") && bytes.length === 1 && bytes[0] <= 1) ||
          (type === "calibrations" && bytes.length === 1 && bytes[0] !== 128) ||
          (type === "hcname" && bytes.length === 11)) {
        Object.assign(result, decodeValue(type, bytes));
      }
    }
  } else if (frameBytes.length === 20 && frameBytes[0] === 17 && frameBytes[1] === 0xb5 &&
      frameBytes[5] === 0x26 && frameBytes[6] !== 0x26 &&
      frameBytes.readUInt32BE(7) === 0xb5040207 &&
      frameBytes.subarray(11,17).every(ticks => ticks <= 144)) {
    const times = Array.from(frameBytes.subarray(11,17), ticks =>
      String(Math.floor(ticks/6)).padStart(2,"0") + ":" + String(ticks%6*10).padStart(2,"0"));
    result.kind = "rf_b504_02_schedule_candidate";
    result.raw_hex = frameBytes.subarray(11,18).toString("hex");
    result.value = [0,2,4].map(i => times[i]+"-"+times[i+1]).join("/");
    result.confirmed = false;
    result.publish_as_sensor = false;
  } else if (kind === "b516_group_05_raw" || kind === "compact_1605_candidate") {
    result.kind = "b516_group_05_raw";
    result.entity = "compact_1605_candidate";
    result.value = Number(encodedValue);
    result.confirmed = false;
    result.publish_as_sensor = false;
  } else if (kind === "b516_group_09_raw" || kind === "compact_1609_candidate") {
    result.kind = "b516_group_09_raw";
    result.entity = "compact_1609_candidate";
    result.value = Number(encodedValue);
    result.confirmed = false;
    result.publish_as_sensor = false;
  } else if (kind === "b516_outside_temperature") {
    result.entity = "rf_b516_01_outside_temp";
    result.value = Number(encodedValue);
    result.unit = "°C";
    result.confirmed = false;
    result.quality = "public_mapping_observed";
    result.publish_as_sensor = false;
  } else if (kind === "b516_group") {
    result.publish_as_sensor = false;
    const match = /^selector=(0x[0-9a-f]{2}) data=([0-9a-f]*)$/iu.exec(encodedValue || "");
    if (match) {
      result.group = match[1].toUpperCase();
      result.raw_hex = match[2].toUpperCase();
      const envelope = result.rf_ebus_envelope;
      const data = frameBytes.subarray(11, 11 + (envelope?.data_count || 0));
      const clockByte = (b, low, high) =>
        (b & 15) <= 9 && (b >> 4) <= 9 && (b >> 4) * 10 + (b & 15) >= low &&
        (b >> 4) * 10 + (b & 15) <= high;
      const dst = envelope?.destination_address;
      if (envelope?.structurally_valid && frameBytes.length === frameBytes[0] + 3 &&
          frameBytes[1] === 0xb5 && frameBytes[5] === 0x15 && dst !== "0x15" &&
          envelope.primary_command === "0xB5" && envelope.secondary_command === "0x16" &&
          envelope.selector === "0x0C" && data.length === 4 && data[0] === 6 && data[3] === 1 &&
          data.readInt16LE(1) !== -32768) {
        result.kind = "rf_b516_0c_temperature_candidate";
        result.value = data.readInt16LE(1) / 256;
        result.raw_hex = data.subarray(1,3).toString("hex");
        result.unit = "°C";
        result.confirmed = false;
      }
      const replyClock = envelope?.structurally_valid && frameBytes.length === frameBytes[0] + 3 &&
        frameBytes[1] === 0xb5 && frameBytes[5] === 0x15 && dst !== "0x15" &&
        envelope.primary_command === "0xB5" && envelope.secondary_command === "0x16" &&
        envelope.selector === "0x08" && data.length === 16;
      if (replyClock) {
        const [,minute,hour,day,month,year] = data;
        const fmt = b => b.toString(16).padStart(2,"0");
        if (clockByte(minute,0,59) && clockByte(hour,0,23) && clockByte(day,1,31) &&
            clockByte(month,1,12) && clockByte(year,0,99)) {
          for (const [kind,value] of [["rf_clock_time",fmt(hour)+":"+fmt(minute)],
            ["rf_clock_date","20"+fmt(year)+"-"+fmt(month)+"-"+fmt(day)]]) {
            process.stdout.write(JSON.stringify({...result,kind,value})+"\n");
          }
        }
      }
      const start = dst === "0x16" && data.length === 12 && data[0] === 2 ? 2 :
        ["0x15","0xFE"].includes(dst) && data.length === 8 && data[0] === 0 ? 1 : 0;
      if (start && envelope.structurally_valid && envelope.selector_repeated_as_first_data_byte &&
          envelope.primary_command === "0xB5" && envelope.secondary_command === "0x16") {
        const [s,m,h,day,month,,year] = data.subarray(start);
        const fmt = b => b.toString(16).padStart(2,"0");
        if (clockByte(s,0,59) && clockByte(m,0,59) && clockByte(h,0,23) &&
            clockByte(day,1,31) && clockByte(month,1,12) && clockByte(year,0,99)) {
          for (const [kind,value] of [["rf_clock_time",[h,m,s].map(fmt).join(":")],
            ["rf_clock_date",["20"+fmt(year),fmt(month),fmt(day)].join("-")]]) {
            process.stdout.write(JSON.stringify({...result,kind,value})+"\n");
          }
        }
      }
      if (envelope?.structurally_valid && envelope.destination_address === "0x16" &&
          envelope.primary_command === "0xB5" && envelope.secondary_command === "0x16" &&
          envelope.selector === "0x02" && data.length === 12 && data[0] === 2 &&
          clockByte(data[2], 0, 59) && clockByte(data[3], 0, 59) && clockByte(data[4], 0, 23) &&
          clockByte(data[5], 1, 31) && clockByte(data[6], 1, 12) && clockByte(data[8], 0, 99) &&
          data.readInt16LE(9) !== -32768) {
        result.kind = "b516_weather_candidate";
        result.raw_hex = data.subarray(9, 11).toString("hex");
        result.value = data.readInt16LE(9) / 256;
        result.unit = "°C";
        result.confirmed = false;
      }
    }
  } else if (kind === "transport_keepalive" ||
             kind === "boiler_status00_request" ||
             kind === "b504_group_request") {
    result.publish_as_sensor = false;
    if (kind === "b504_group_request") result.group = encodedValue;
  } else if (kind === "register_read") {
    const [register, offset] = encodedValue.split("/");
    const key = `${normalizeHex(register)}/${normalizeHex(offset)}`;
    applyRegisterDefinition(result, key);
  } else if (kind === "register_value") {
    const [address, rawHex = ""] = encodedValue.split("=");
    const [register, offset] = address.split("/");
    const key = `${normalizeHex(register)}/${normalizeHex(offset)}`;
    const bytes = rawHex.match(/../gu)?.map((value) => parseInt(value, 16)) || [];
    const definitionIsUnique = applyRegisterDefinition(result, key);
    result.raw_hex = rawHex;
    if (definitionIsUnique) {
      Object.assign(result, decodeValue(result.value_type, bytes));
    } else {
      result.value = null;
    }
  }

  process.stdout.write(`${JSON.stringify(result)}\n`);
});

