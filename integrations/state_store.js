"use strict";

function clone(value) {
  return JSON.parse(JSON.stringify(value));
}

class StateStore {
  constructor(model, options = {}) {
    this.model = model;
    this.includeSensitive = Boolean(options.includeSensitive);
    this.metadata = new Map(model.fields.map((field) => [field.key, field]));
    this.states = new Map();
    this.events = [];
    this.messagesSeen = 0;
  }

  ingest(message) {
    this.messagesSeen++;
    if (message.message_type === "state") {
      if (!this.metadata.has(message.field_key)) throw new Error(`Unknown field key: ${message.field_key}`);
      this.states.set(message.field_key, clone(message.payload));
      return;
    }
    if (message.message_type === "diagnostic_event") {
      this.events.push(clone(message));
      if (this.events.length > 100) this.events.shift();
    }
  }

  visible(field) {
    return this.includeSensitive || !field.sensitive;
  }

  health() {
    return {
      status: "ok",
      mode: "read_only",
      schema_version: this.model.schema_version,
      messages_seen: this.messagesSeen,
      populated_fields: this.states.size,
      diagnostic_events: this.events.length,
    };
  }

  stateSnapshot() {
    return {
      schema_version: this.model.schema_version,
      mode: "read_only",
      fields: Object.fromEntries([...this.states.entries()].filter(([key]) => this.visible(this.metadata.get(key)))),
    };
  }

  fieldsSnapshot() {
    return {
      schema_version: this.model.schema_version,
      mode: "read_only",
      fields: this.model.fields.filter((field) => this.visible(field)).map((field) => ({
        key: field.key,
        name: field.name,
        register: field.register,
        offset: field.offset,
        category: field.category,
        value_type: field.value_type,
        unit: field.unit,
        quality: field.quality,
        diagnostic: field.diagnostic,
        state: this.states.get(field.key) || null,
      })),
    };
  }

  fieldByAddress(register, offset) {
    const normalizedRegister = `0x${register.toUpperCase().padStart(2, "0")}`;
    const normalizedOffset = `0x${offset.toUpperCase().padStart(2, "0")}`;
    const field = this.model.fields.find((item) => item.register === normalizedRegister && item.offset === normalizedOffset);
    if (!field || !this.visible(field)) return null;
    return { metadata: field, state: this.states.get(field.key) || null };
  }

  fibaroSnapshot() {
    const fields = this.model.fields.filter((field) => field.fibaro.enabled_by_default && this.visible(field));
    return {
      schema_version: this.model.schema_version,
      mode: "read_only",
      fields: Object.fromEntries(fields.map((field) => [field.key, this.states.get(field.key) || {
        value: null,
        unit: field.unit,
        quality: "stale",
        source: null,
        updated_at: null,
        age_s: null,
      }])),
    };
  }

  eventSnapshot() {
    return { schema_version: this.model.schema_version, events: clone(this.events) };
  }
}

function jsonResponse(response, status, body) {
  const data = `${JSON.stringify(body, null, 2)}\n`;
  response.writeHead(status, {
    "content-type": "application/json; charset=utf-8",
    "cache-control": "no-store",
    "content-length": Buffer.byteLength(data),
  });
  response.end(data);
}

function createRequestHandler(store) {
  return (request, response) => {
    if (request.method !== "GET") {
      jsonResponse(response, 405, { error: "method_not_allowed", read_only: true });
      return;
    }
    const url = new URL(request.url, "http://localhost");
    if (url.pathname === "/health" || url.pathname === "/diagnostics.json") {
      jsonResponse(response, 200, store.health());
    } else if (url.pathname === "/api/v1/state") {
      jsonResponse(response, 200, store.stateSnapshot());
    } else if (url.pathname === "/api/v1/fields") {
      jsonResponse(response, 200, store.fieldsSnapshot());
    } else if (url.pathname === "/api/v1/events") {
      jsonResponse(response, 200, store.eventSnapshot());
    } else if (url.pathname === "/data.json") {
      jsonResponse(response, 200, store.fibaroSnapshot());
    } else {
      const match = url.pathname.match(/^\/api\/v1\/fields\/([0-9a-f]{1,2})\/([0-9a-f]{1,2})$/iu);
      if (match) {
        const field = store.fieldByAddress(match[1], match[2]);
        jsonResponse(response, field ? 200 : 404, field || { error: "field_not_found" });
      } else {
        jsonResponse(response, 404, { error: "not_found" });
      }
    }
  };
}

module.exports = { StateStore, createRequestHandler };
