#!/usr/bin/env node

const assert = require("assert");
const fs = require("fs");
const path = require("path");

const generated = path.join(__dirname, "generated");
const model = JSON.parse(fs.readFileSync(path.join(generated, "integration-model.json"), "utf8"));
const discovery = JSON.parse(fs.readFileSync(path.join(generated, "home-assistant-discovery.json"), "utf8"));

assert.strictEqual(model.mode, "read_only");
assert.strictEqual(model.summary.mapped_register_field_count, 124);
assert.ok(model.fields.find(f => f.model === "KeyCodeforConfigMenu").sensitive);
assert.strictEqual(model.summary.unmapped_register_field_count, 3);
assert.strictEqual(model.summary.compact_rf_field_count, 2);
assert.strictEqual(model.summary.documented_rf_field_count, 1);

const keys = model.fields.map((field) => field.key);
assert.strictEqual(new Set(keys).size, keys.length, "Field keys must be unique");

const unknownKeys = model.fields.filter((field) => field.diagnostic && field.register).map((field) => field.key).sort();
assert.deepStrictEqual(unknownKeys, ["unknown_13_00", "unknown_4c_00", "unknown_ca_00"]);

for (const field of model.fields) {
  assert.strictEqual(field.read_only, true, `${field.key} must remain read-only`);
  assert.ok(!JSON.stringify(field).includes("command_topic"), `${field.key} must not define a command topic`);
  if (field.sensitive || field.diagnostic) {
    assert.strictEqual(field.home_assistant_enabled_default, false, `${field.key} must not be discovered by default`);
  }
  if (field.home_assistant_enabled_default) {
    assert.strictEqual(field.observations.value_observed, true, `${field.key} needs an observed value`);
    assert.strictEqual(field.sensitive, false, `${field.key} must not be sensitive`);
    assert.strictEqual(field.diagnostic, false, `${field.key} must not be diagnostic`);
  }
}

assert.strictEqual(discovery.length, model.summary.home_assistant_enabled_default_count);
assert.ok(model.fields.some((field) => field.key === "rf_compact_1605_candidate" && !field.home_assistant_enabled_default));
assert.ok(model.fields.some((field) => field.key === "rf_compact_1609_candidate" && !field.home_assistant_enabled_default));
assert.ok(!model.fields.some((field) => field.key === "rf_outside_temperature"), "Unverified 16/05 data must not be exposed as outside temperature");
assert.ok(model.fields.some((field) => field.key === "reg_62_00_outside_temp" && !field.home_assistant_enabled_default));
assert.ok(model.fields.some((field) => field.key === "rf_b516_01_outside_temp" && !field.home_assistant_enabled_default));

process.stdout.write(`Validated ${model.fields.length} fields and ${discovery.length} default Home Assistant entities.\n`);
