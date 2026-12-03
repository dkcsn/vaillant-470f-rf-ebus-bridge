#!/usr/bin/env node

"use strict";

const assert = require("assert");
const fs = require("fs");
const path = require("path");
const { StateStore } = require("./state_store");

const model = JSON.parse(fs.readFileSync(path.join(__dirname, "generated", "integration-model.json"), "utf8"));
const store = new StateStore(model);

store.ingest({
  message_type: "state",
  field_key: "reg_5a_00_lcd_contrast_value",
  payload: {
    value: 10,
    unit: null,
    quality: "confirmed_mapping",
    source: "rf",
    updated_at: null,
    age_s: null,
    raw_hex: "0A",
  },
});

assert.equal(store.health().populated_fields, 1);
assert.equal(store.stateSnapshot().fields.reg_5a_00_lcd_contrast_value.value, 10);
assert.equal(store.fibaroSnapshot().fields.reg_5a_00_lcd_contrast_value.value, 10);
assert.equal(store.fieldsSnapshot().fields.some((field) => field.key === "reg_54_00_phone_number"), false);
assert.throws(() => store.ingest({ message_type: "state", field_key: "not_a_field", payload: {} }), /Unknown field/u);

process.stdout.write("Validated read-only state store, Fibaro shape, and sensitive-field exclusion.\n");
