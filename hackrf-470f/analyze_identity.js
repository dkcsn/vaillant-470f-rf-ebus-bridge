#!/usr/bin/env node

const crypto = require("crypto");

function usage() {
  process.stderr.write(
    "Usage: node analyze_identity.js <serial> <4-byte-hex-id>\n" +
      "Example: node analyze_identity.js '<private-serial>' '00112233'\n",
  );
  process.exit(2);
}

const [, , serial, rawId] = process.argv;
if (!serial || !rawId) usage();

const normalizedId = rawId.replace(/[^0-9a-f]/giu, "").toUpperCase();
if (!/^[0-9A-F]{8}$/u.test(normalizedId)) usage();

const idBytes = Buffer.from(normalizedId, "hex");
const reversedId = Buffer.from(idBytes).reverse().toString("hex").toUpperCase();
const targets = new Set([normalizedId, reversedId]);

function crc32(value) {
  let checksum = 0xffffffff;
  for (const byte of Buffer.from(value)) {
    checksum ^= byte;
    for (let bit = 0; bit < 8; bit++) {
      checksum =
        (checksum >>> 1) ^ ((checksum & 1) !== 0 ? 0xedb88320 : 0);
    }
  }
  return (checksum ^ 0xffffffff) >>> 0;
}

function fnv1a(value) {
  let hash = 0x811c9dc5;
  for (const byte of Buffer.from(value)) {
    hash ^= byte;
    hash = Math.imul(hash, 0x01000193) >>> 0;
  }
  return hash;
}

function djb2(value) {
  let hash = 5381;
  for (const byte of Buffer.from(value)) {
    hash = (Math.imul(hash, 33) + byte) >>> 0;
  }
  return hash;
}

function hex32(value) {
  return value.toString(16).padStart(8, "0").toUpperCase();
}

const decimalDigits = serial.replace(/\D/gu, "");
const bcdBytes = [];
for (let index = 0; index + 1 < decimalDigits.length; index += 2) {
  bcdBytes.push(parseInt(decimalDigits.slice(index, index + 2), 16));
}
const bcdBuffer = Buffer.from(bcdBytes);

const serialVariants = [serial, [...serial].reverse().join("")];
const hashMatches = [];
for (const variant of serialVariants) {
  for (let start = 0; start < variant.length; start++) {
    for (let end = start + 1; end <= variant.length; end++) {
      const fragment = variant.slice(start, end);
      for (const [algorithm, hash] of [
        ["CRC-32", crc32],
        ["FNV-1a-32", fnv1a],
        ["DJB2-32", djb2],
      ]) {
        if (targets.has(hex32(hash(fragment)))) {
          hashMatches.push({ algorithm, fragment_start: start, fragment_length: fragment.length });
        }
      }
    }
  }
}

const digestMatches = [];
for (const algorithm of ["md5", "sha1", "sha256"]) {
  for (const variant of serialVariants) {
    const digest = crypto.createHash(algorithm).update(variant).digest();
    const first = digest.subarray(0, 4).toString("hex").toUpperCase();
    const last = digest.subarray(-4).toString("hex").toUpperCase();
    if (targets.has(first) || targets.has(last)) digestMatches.push({ algorithm });
  }
}

const decimalFields = {
  production_year_week: serial.slice(2, 6),
  article_number: serial.slice(6, 16),
  plant_code: serial.slice(16, 20),
  production_sequence: serial.slice(20, 26),
};
const bigEndian = idBytes.readUInt32BE(0);
const littleEndian = idBytes.readUInt32LE(0);

const result = {
  input_redacted: true,
  serial_length: serial.length,
  serial_shape_matches_vaillant_28_character_format:
    /^21\d{24}N[0-9A-Z]$/u.test(serial),
  id_length_bytes: idBytes.length,
  direct_ascii_match: serial.toUpperCase().includes(normalizedId),
  reverse_ascii_match: serial.toUpperCase().includes(reversedId),
  direct_bcd_match: bcdBuffer.includes(idBytes),
  reverse_bcd_match: bcdBuffer.includes(Buffer.from(idBytes).reverse()),
  decimal_field_match: Object.values(decimalFields)
    .map(Number)
    .some((value) => value === bigEndian || value === littleEndian),
  common_32_bit_hash_matches: hashMatches,
  common_digest_edge_matches: digestMatches,
  one_byte_bcd_overlap_count: [...new Set(idBytes)].filter((byte) => bcdBytes.includes(byte)).length,
};

process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
