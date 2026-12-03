#!/usr/bin/env node

const fs = require("fs");
const http = require("http");
const path = require("path");
const readline = require("readline");
const { StateStore, createRequestHandler } = require("./state_store");

function option(name, fallback) {
  const index = process.argv.indexOf(name);
  return index >= 0 ? process.argv[index + 1] : fallback;
}

const bindAddress = option("--bind", "127.0.0.1");
const port = Number(option("--port", "8787"));
const includeSensitive = process.argv.includes("--include-sensitive");
const noHttp = process.argv.includes("--no-http");
if (!Number.isInteger(port) || port < 0 || port > 65535) {
  process.stderr.write("Port must be an integer from 0 to 65535.\n");
  process.exit(2);
}

const model = JSON.parse(fs.readFileSync(path.join(__dirname, "generated", "integration-model.json"), "utf8"));
const store = new StateStore(model, { includeSensitive });

if (!noHttp) {
  const server = http.createServer(createRequestHandler(store));
  server.listen(port, bindAddress, () => {
    const address = server.address();
    process.stderr.write(`Read-only HTTP state API listening on http://${bindAddress}:${address.port}\n`);
  });
}

const input = readline.createInterface({ input: process.stdin });
input.on("line", (line) => {
  if (!line.trim()) return;
  let message;
  try {
    message = JSON.parse(line);
    store.ingest(message);
  } catch (error) {
    process.stderr.write(`Rejected contract message: ${error.message}\n`);
    process.exitCode = 2;
    return;
  }

  if (message.message_type === "state" && message.mqtt_publish_enabled) {
    const attributes = { ...message.payload };
    delete attributes.value;
    process.stdout.write(`${JSON.stringify({
      topic: message.topic,
      payload: JSON.stringify(message.payload),
      qos: message.qos,
      retain: message.retain,
    })}\n`);
    process.stdout.write(`${JSON.stringify({
      topic: message.attributes_topic,
      payload: JSON.stringify(attributes),
      qos: message.qos,
      retain: message.retain,
    })}\n`);
  }
});
