/*
 * CalorBridge 470f passive receiver firmware.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The onboarding/web architecture and ESP8266 CC1101 pin profile are adapted
 * from dkcsn/multical21-reader-firmware. RF transport and decoding are new for
 * the passively observed calorMATIC 470f protocol.
 */

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include <ESP8266WebServer.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <PubSubClient.h>
#include <SPI.h>
#include <user_interface.h>
#include <integration_fields.h>
#include "display_identity.h"
#include "weather_block.h"
#include "register_reply.h"
#include "packet_signal.h"
#include "rf_tx.h"

namespace {

calorbridge::RegisterLookup registerLookup;
calorbridge::DisplayIdentity detectedDisplay;
calorbridge::PacketSignal packetSignal;
calorbridge::ExperimentalTxState experimentalTx;
#if defined(CALORBRIDGE_ACTIVE_READS)
constexpr bool kActiveReadBuild = true;
constexpr char kFirmwareVersion[] = "0.5.22";
#if defined(CALORBRIDGE_TX_BENCH)
constexpr char kFirmwareMode[] = "active_read5_bench";
#else
constexpr char kFirmwareMode[] = "active_read5";
#endif
// Normal active-development power. TI's 868 MHz table specifies 0x50 as
// 0 dBm; the active build sends only captured read/transport frames.
#if defined(CALORBRIDGE_TX_BENCH)
// Short-range RF measurement only; never use this profile as the installed
// build. The command set and frame allowlist stay identical to active_read5.
constexpr uint8_t kCcPaTable = 0xC5;
constexpr int8_t kCcTxPowerDbm = 10;
#else
constexpr uint8_t kCcPaTable = 0x50;
constexpr int8_t kCcTxPowerDbm = 0;
#endif
#else
constexpr bool kActiveReadBuild = false;
constexpr char kFirmwareVersion[] = "0.4.11";
constexpr char kFirmwareMode[] = "read_only";
// RX-only builds retain the original zero PA setting as a defence in depth.
constexpr uint8_t kCcPaTable = 0x00;
constexpr int8_t kCcTxPowerDbm = -30;
#endif
constexpr char kVerifiedBaselineVersion[] = "0.1.0";
constexpr uint32_t kConfigMagic = 0x43423437;  // CB47
constexpr size_t kEepromSize = 1024;
constexpr uint8_t kCsn = D8;
constexpr uint8_t kGdo0 = D2;
constexpr uint8_t kLed = D4;
constexpr uint8_t kMaxPacket = 61;
constexpr uint8_t kMaxIdentities = 8;
constexpr uint8_t kPacketQueueDepth = 8;
// A controlled display edit can emit a burst of frames. Keep enough recent
// history to compare the before/after sequence without making the ESP8266
// HTTP response or static RAM unbounded.
constexpr uint8_t kPacketHistoryDepth = 32;
constexpr uint8_t kPacketFamilyDepth = 16;
constexpr uint8_t kPacketFamilyKeyLength = 13;
constexpr uint8_t kB516GroupDepth = 12;
constexpr uint8_t kB516DataMax = 48;
constexpr uint32_t kSpiClockHz = 4000000;
constexpr uint32_t kRssiSampleIntervalMs = 50;
constexpr uint32_t kWifiConnectTimeoutMs = 10000;
constexpr uint32_t kWifiReconnectIntervalMs = 15000;
constexpr uint32_t kFieldStaleAfterMs = 300000;

constexpr uint8_t kCcSres = 0x30;
constexpr uint8_t kCcScal = 0x33;
constexpr uint8_t kCcSrx = 0x34;
#if defined(CALORBRIDGE_ACTIVE_READS)
constexpr uint8_t kCcStx = 0x35;
constexpr uint8_t kCcSftx = 0x3B;
constexpr uint8_t kCcTxFifo = 0x3F;
constexpr uint8_t kCcTxBytes = 0x3A;
#endif
constexpr uint8_t kCcSidle = 0x36;
constexpr uint8_t kCcSfrx = 0x3A;
constexpr uint8_t kCcRxFifo = 0x3F;
constexpr uint8_t kCcRxBytes = 0x3B;
constexpr uint8_t kCcMarcState = 0x35;
constexpr uint8_t kCcIdleState = 0x01;
constexpr uint8_t kCcFreqEst = 0x32;
constexpr uint8_t kCcPktStatus = 0x38;
constexpr uint8_t kCcRssi = 0x34;

struct Config {
  uint32_t magic;
  char deviceName[33];
  char wifiSsid[33];
  char wifiPassword[65];
  bool identityFilterEnabled;
  uint8_t identity[4];
  bool mqttEnabled;
  bool mqttRetain;
  char mqttHost[129];
  uint16_t mqttPort;
  char mqttUsername[65];
  char mqttPassword[65];
  char mqttBaseTopic[65];
  char otaPassword[33];
  char activeReadPassword[33];
  uint8_t txCalibrationVersion;
  int8_t txFrequencyOffsetSteps;
};

struct FieldState {
  bool available = false;
  bool booleanValue = false;
  bool isBoolean = false;
  double number = 0;
  String text;
  String rawHex;
  String quality;
  uint32_t updatedMillis = 0;
};

struct RadioStats {
  bool present = false;
  uint8_t partnum = 0;
  uint8_t version = 0;
  uint8_t paTableReadback = 0;
  uint8_t marcState = 0;
  int8_t frequencyEstimate = 0;
  uint8_t packetStatus = 0;
  uint8_t rxBytes = 0;
  int16_t rssiDbm = -127;
  int16_t peakRssiDbm = -127;
  uint32_t rssiSamples = 0;
  uint32_t crcValid = 0;
  uint32_t crcRejected = 0;
  uint32_t filtered = 0;
  uint32_t filterAccepted = 0;
  uint32_t fifoOverflow = 0;
  uint32_t queueOverflow = 0;
  uint32_t spiTimeouts = 0;
  uint32_t recoveries = 0;
  uint32_t blockedStrobes = 0;
  uint32_t packetInterrupts = 0;
  uint32_t lastPacketMillis = 0;
  String lastRaw;
} radioStats;

struct RadioPacket {
  uint8_t length = 0;
  uint8_t data[kMaxPacket] = {};
  uint8_t rawRssi = 0;
  uint8_t lqi = 0;
  int8_t frequencyEstimate = 0;
  uint32_t receivedMillis = 0;
};

struct PacketFamily {
  bool used = false;
  uint8_t keyLength = 0;
  uint8_t key[kPacketFamilyKeyLength] = {};
  RadioPacket last;
  uint32_t count = 0;
  uint32_t firstMillis = 0;
  uint32_t lastMillis = 0;
};

struct B516Group {
  bool used = false;
  uint8_t identity[4] = {};
  uint8_t destination = 0;
  uint8_t selector = 0;
  uint8_t declaredCount = 0;
  uint8_t dataLength = 0;
  uint8_t data[kB516DataMax] = {};
  uint8_t changed[kB516DataMax] = {};
  uint32_t count = 0;
  uint32_t changeCount = 0;
  uint32_t firstMillis = 0;
  uint32_t lastMillis = 0;
};

Config config;
// Most known registers are only mentioned. Allocate Strings after a value arrives.
struct ObservedStates {
  FieldState* entries[calorbridge::kFieldDefinitionCount] = {};
  const FieldState empty{};
  const FieldState& operator[](size_t i) const { return entries[i] ? *entries[i] : empty; }
  FieldState* acquire(size_t i) {
    if (!entries[i]) entries[i] = new(std::nothrow) FieldState();
    return entries[i];
  }
} states;
uint32_t registerMentions[calorbridge::kFieldDefinitionCount] = {};
bool pendingStatePublish[calorbridge::kFieldDefinitionCount] = {};
// Monotonic revision for HTTP integrations. It advances only when a decoded
// RF field update is accepted, matching the point at which MQTT is queued.
uint32_t stateRevision = 0;
uint32_t lastStateUpdateMillis = 0;
uint8_t observedIdentities[kMaxIdentities][4] = {};
uint32_t observedCounts[kMaxIdentities] = {};
uint8_t observedIdentityCount = 0;
RadioPacket packetQueue[kPacketQueueDepth];
RadioPacket packetHistory[kPacketHistoryDepth];
PacketFamily packetFamilies[kPacketFamilyDepth];
B516Group b516Groups[kB516GroupDepth];
uint8_t packetQueueHead = 0;
uint8_t packetQueueTail = 0;
uint8_t packetQueueCount = 0;
uint8_t packetHistoryHead = 0;
uint8_t packetHistoryCount = 0;
uint32_t packetHistoryTotal = 0;
uint8_t packetFamilyCount = 0;
uint8_t b516GroupCount = 0;
volatile uint8_t packetIrqPending = 0;
volatile uint32_t packetIrqTotal = 0;
bool setupApMode = false;
bool wifiScanStarted = false;
bool mdnsStarted = false;
bool otaStarted = false;
String otaPassword;
bool webUploadActive = false;
bool webUploadComplete = false;
uint32_t wifiConnectStarted = 0;
uint32_t lastWifiReconnectAttempt = 0;
wl_status_t lastReportedWifiStatus = WL_NO_SHIELD;
uint32_t lastRadioHealth = 0;
uint32_t lastMqttAttempt = 0;
uint32_t lastRssiSampleMillis = 0;

#if defined(CALORBRIDGE_ACTIVE_READS)
// These are an immutable, observed B5 09/29 read-only probe set. Every
// address had a captured request/reply pair or independently verified reply
// decoder entry. No user-supplied bytes are ever sent over RF.
struct ReadProbe {
  const char* key;
  uint8_t reg;
  uint8_t offset;
};
constexpr ReadProbe kReadProbes[] = {
  {"room_temp_correction", 0x57, 0x00},
  {"lcd_contrast", 0x5A, 0x00},
  {"hc_name_1", 0x3F, 0x00},
  {"hc_name_2", 0x3F, 0x08},
  {"language_variant", 0x16, 0x00},
};
constexpr uint8_t kReadProbeCount = sizeof(kReadProbes) / sizeof(kReadProbes[0]);
constexpr uint8_t kReadProbeCopies = 3;
constexpr uint32_t kActiveFrameGapMs = 550;

struct ReadProbeRun {
  bool active = false;
  bool waiting = false;
  uint8_t bootstrapIndex = 0;
  uint8_t index = 0;
  uint8_t pendingIndex = 0;
  uint8_t copy = 0;
  uint8_t sent = 0;
  uint8_t replies = 0;
  uint8_t noRfReply = 0;
  uint8_t transportFailures = 0;
  uint32_t sentAt = 0;
} readProbeRun;

struct B513ProbeRun {
  bool active = false;
  uint8_t bootstrapIndex = 0;
  uint8_t index = 0;
  uint8_t sent = 0;
  uint8_t transportFailures = 0;
  uint32_t sentAt = 0;
  uint32_t acceptedAtStart = 0;
  uint32_t acceptedDuringWindow = 0;
} b513ProbeRun;

struct B513StartupProbe { uint8_t destination; uint8_t reg; uint8_t offset; };
constexpr B513StartupProbe kB513StartupProbes[] = {
  {0x15,0x1A,0x00},{0x15,0x7E,0x00},{0x15,0x50,0x00},{0x15,0x51,0x00},{0x15,0x4F,0x00},{0x15,0x7A,0x00},{0x15,0x87,0x00},
  {0x26,0x27,0x00},{0x26,0x35,0x00},{0x26,0x31,0x00},{0x26,0x3B,0x00},{0x26,0x34,0x00},{0x26,0x3E,0x00},{0x26,0x30,0x00},
  {0x26,0x44,0x00},{0x26,0x46,0x00},{0x26,0x47,0x00},{0x26,0x49,0x00},{0x26,0x4A,0x00},{0x23,0x81,0x00},{0x23,0x9E,0x00},{0x26,0x5D,0x00}
};
constexpr uint8_t kB513StartupProbeCount = sizeof(kB513StartupProbes) / sizeof(kB513StartupProbes[0]);

String serialCommand;
#endif

ESP8266WebServer server(80);
#if defined(CALORBRIDGE_ACTIVE_READS)
constexpr char kActiveSessionCookie[] = "cb470_active";
constexpr uint32_t kActiveSessionDurationMs = 30UL * 60UL * 1000UL;
String activeSessionToken;
uint32_t activeSessionExpires = 0;

bool activeSessionAuthorized() {
  if (!activeSessionToken.length() || static_cast<int32_t>(activeSessionExpires - millis()) <= 0) {
    activeSessionToken = "";
    return false;
  }
  const String expected = String(kActiveSessionCookie) + "=" + activeSessionToken;
  const String cookie = server.header("Cookie");
  const int start = cookie.indexOf(expected);
  const int end = start + expected.length();
  return start >= 0 && (end == cookie.length() || cookie.charAt(end) == ';');
}

bool activeReadAuthorized() {
  return activeSessionAuthorized() || (config.activeReadPassword[0] && server.hasArg("password") &&
         server.arg("password") == config.activeReadPassword);
}

String newActiveSessionToken() {
  char token[17];
  snprintf(token, sizeof(token), "%08lx%08lx", static_cast<unsigned long>(os_random()),
           static_cast<unsigned long>(os_random()));
  return String(token);
}
#endif
DNSServer dnsServer;
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

String htmlEscape(const String& input) {
  String out = input;
  out.replace("&", "&amp;"); out.replace("<", "&lt;");
  out.replace(">", "&gt;"); out.replace("\"", "&quot;");
  return out;
}

String jsonEscape(const String& input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); ++i) {
    const char c = input[i];
    if (c == '\\' || c == '\"') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (static_cast<uint8_t>(c) >= 0x20) out += c;
  }
  return out;
}

String hexBytes(const uint8_t* data, size_t length, bool spaces = false) {
  static const char digits[] = "0123456789ABCDEF";
  String out;
  out.reserve(length * (spaces ? 3 : 2));
  for (size_t i = 0; i < length; ++i) {
    if (spaces && i) out += ' ';
    out += digits[data[i] >> 4]; out += digits[data[i] & 0x0F];
  }
  return out;
}

// The live RF trace is intentionally local, but it must not turn installer
// contact details entered on the controller into a LAN-readable API value.
// F47 uses B5 09/0E register 54/00 for this text field. Preserve enough
// structure for a protocol trace while redacting the complete envelope.
bool isSensitiveRegisterWrite(const RadioPacket& packet) {
  if (packet.length < 13 || packet.data[0] != 0xB5 || packet.data[6] != 0xB5) return false;
  const uint8_t* body = packet.data + 7;
  return body[0] == 0x09 && body[1] == 0x0E && body[3] == 0x0E &&
         body[4] == 0x54 && body[5] == 0x00;
}

String packetHistoryHex(const RadioPacket& packet, bool spaces = false) {
  if (isSensitiveRegisterWrite(packet)) return F("REDACTED_SENSITIVE_REGISTER_54_00");
  return hexBytes(packet.data, packet.length, spaces);
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool parseIdentity(String value, uint8_t output[4]) {
  value.replace(" ", ""); value.replace(":", ""); value.replace("-", "");
  if (value.length() != 8) return false;
  for (uint8_t i = 0; i < 4; ++i) {
    const int high = hexNibble(value[i * 2]);
    const int low = hexNibble(value[i * 2 + 1]);
    if (high < 0 || low < 0) return false;
    output[i] = static_cast<uint8_t>((high << 4) | low);
  }
  return true;
}

void setDefaults() {
  memset(&config, 0, sizeof(config));
  config.magic = kConfigMagic;
  strncpy(config.deviceName, "calorbridge-470f", sizeof(config.deviceName) - 1);
  strncpy(config.mqttBaseTopic, "vaillant470f", sizeof(config.mqttBaseTopic) - 1);
  config.mqttPort = 1883;
  config.mqttRetain = true;
  config.txCalibrationVersion = 2;
  config.txFrequencyOffsetSteps = 0;
}

void loadConfig() {
  EEPROM.begin(kEepromSize);
  EEPROM.get(0, config);
  if (config.magic != kConfigMagic) { setDefaults(); EEPROM.put(0, config); EEPROM.commit(); }
  config.deviceName[32] = 0; config.wifiSsid[32] = 0; config.wifiPassword[64] = 0;
  config.mqttHost[128] = 0; config.mqttUsername[64] = 0; config.mqttPassword[64] = 0;
  config.mqttBaseTopic[64] = 0;
  config.otaPassword[32] = 0; config.activeReadPassword[32] = 0;
  if (config.txCalibrationVersion == 1) {
    // Version 1 adjusted FREQ0 in 396.7 Hz frequency-word increments. Version
    // 2 uses the intended signed FSCTRL0.FREQOFF correction register, whose
    // increment is four times larger. Preserve the physical correction during
    // migration instead of applying the old number as a new register value.
    const int legacy = config.txFrequencyOffsetSteps;
    config.txFrequencyOffsetSteps = static_cast<int8_t>(
        legacy >= 0 ? (legacy + 2) / 4 : (legacy - 2) / 4);
    config.txCalibrationVersion = 2;
    EEPROM.put(0, config);
    EEPROM.commit();
  } else if (config.txCalibrationVersion != 2) {
    config.txCalibrationVersion = 2;
    config.txFrequencyOffsetSteps = 0;
    EEPROM.put(0, config);
    EEPROM.commit();
  }
  // Existing EEPROM records predate these two fields. Treat erased or invalid
  // trailing bytes as an unset credential without resetting Wi-Fi or RF setup.
  for (char* value : {config.otaPassword, config.activeReadPassword}) {
    for (uint8_t i = 0; value[i]; ++i) {
      if (static_cast<uint8_t>(value[i]) < 0x20 || static_cast<uint8_t>(value[i]) > 0x7e) {
        value[0] = 0;
        break;
      }
    }
  }
}

uint8_t ccFrequencyOffsetRegister() {
  // FSCTRL0.FREQOFF is an 8-bit two's-complement value. The CC1101 adds it to
  // the synthesizer base frequency for both receive and transmit; at a 26 MHz
  // crystal each increment is 26 MHz / 2^14 = 1.586914 kHz.
  return static_cast<uint8_t>(config.txFrequencyOffsetSteps);
}

void saveConfig() { config.magic = kConfigMagic; EEPROM.put(0, config); EEPROM.commit(); }

void serviceOta() {
  if (setupApMode || WiFi.status() != WL_CONNECTED) {
    if (otaStarted) ArduinoOTA.end();
    otaStarted = false;
    return;
  }
  if (!otaStarted) {
    struct OtaKey { uint32_t magic; uint8_t bytes[16]; } key;
    constexpr unsigned keyOffset = 768;
    static_assert(sizeof(Config) <= keyOffset && keyOffset + sizeof(key) <= kEepromSize,
                  "Reserve a separate EEPROM area for the OTA credential");
    if (config.otaPassword[0]) {
      otaPassword = config.otaPassword;
    } else {
      EEPROM.get(keyOffset, key);
      if (key.magic != 0x4f544131) {
        key.magic = 0x4f544131;
        ESP.random(key.bytes, sizeof(key.bytes));
        EEPROM.put(keyOffset, key);
      }
      if (!EEPROM.commit()) return;
      otaPassword = hexBytes(key.bytes, sizeof(key.bytes));
    }
    if (otaPassword.length() < 8 || otaPassword.length() > 32) return;
    ArduinoOTA.setPassword(otaPassword.c_str());
    ArduinoOTA.setHostname(config.deviceName);
    ArduinoOTA.begin(false);  // The web interface already owns mDNS.
    otaStarted = true;
  }
  ArduinoOTA.handle();
}

void ccSelect() { digitalWrite(kCsn, LOW); }
void ccDeselect() { digitalWrite(kCsn, HIGH); }

bool ccWaitReady() {
  const uint32_t started = micros();
  while (digitalRead(MISO) == HIGH) {
    if (micros() - started > 3000) {
      ++radioStats.spiTimeouts;
      return false;
    }
  }
  return true;
}

bool ccBeginTransaction() {
  SPI.beginTransaction(SPISettings(kSpiClockHz, MSBFIRST, SPI_MODE0));
  ccSelect();
  if (ccWaitReady()) return true;
  ccDeselect();
  SPI.endTransaction();
  return false;
}

void ccEndTransaction() {
  ccDeselect();
  SPI.endTransaction();
}

bool ccWrite(uint8_t address, uint8_t value) {
  if (!ccBeginTransaction()) return false;
  SPI.transfer(address);
  SPI.transfer(value);
  ccEndTransaction();
  return true;
}

#if defined(CALORBRIDGE_ACTIVE_READS)
bool ccWriteBurst(uint8_t address, const uint8_t* input, uint8_t length) {
  if (!ccBeginTransaction()) return false;
  SPI.transfer(address | 0x40);
  for (uint8_t i = 0; i < length; ++i) SPI.transfer(input[i]);
  ccEndTransaction();
  return true;
}
#endif

bool ccRead(uint8_t address, uint8_t& value, bool status = false) {
  if (!ccBeginTransaction()) return false;
  SPI.transfer(address | (status ? 0xC0 : 0x80));
  value = SPI.transfer(0);
  ccEndTransaction();
  return true;
}

bool ccReadBurst(uint8_t address, uint8_t* output, uint8_t length) {
  if (!ccBeginTransaction()) return false;
  SPI.transfer(address | 0xC0);
  for (uint8_t i = 0; i < length; ++i) output[i] = SPI.transfer(0);
  ccEndTransaction();
  return true;
}

bool ccRawStrobe(uint8_t command) {
  if (!ccBeginTransaction()) return false;
  SPI.transfer(command);
  ccEndTransaction();
  return true;
}

bool ccStrobe(uint8_t command) {
  switch (command) {
    case kCcSres:
    case kCcScal:
    case kCcSrx:
    case kCcSidle:
    case kCcSfrx:
      return ccRawStrobe(command);
    default:
      ++radioStats.blockedStrobes;
      return false;
  }
}

bool ccReset() {
  SPI.beginTransaction(SPISettings(kSpiClockHz, MSBFIRST, SPI_MODE0));
  ccDeselect(); delayMicroseconds(5); ccSelect(); delayMicroseconds(10);
  ccDeselect(); delayMicroseconds(50); ccSelect();
  if (!ccWaitReady()) { ccDeselect(); SPI.endTransaction(); return false; }
  SPI.transfer(kCcSres);
  if (!ccWaitReady()) { ccDeselect(); SPI.endTransaction(); return false; }
  ccDeselect();
  SPI.endTransaction();
  delay(2);
  return true;
}

void ccRecoverRx(const __FlashStringHelper* reason) {
  ++radioStats.recoveries;
  Serial.print(F("{\"message_type\":\"radio_recovery\",\"reason\":\""));
  Serial.print(reason);
  Serial.println(F("\"}"));
  ccStrobe(kCcSidle);
  delayMicroseconds(100);
  ccStrobe(kCcSfrx);
  ccStrobe(kCcSrx);
}

#if defined(CALORBRIDGE_ACTIVE_READS)
bool ccWaitForMarcState(uint8_t expected, uint32_t timeoutMs) {
  const uint32_t started = millis();
  uint8_t marcState = 0;
  while (millis() - started < timeoutMs) {
    if (ccRead(kCcMarcState, marcState, true) && (marcState & 0x1F) == expected) return true;
    delayMicroseconds(100);
  }
  return false;
}

bool ccEnterIdleForTx() {
  return ccStrobe(kCcSidle) && ccWaitForMarcState(kCcIdleState, 10);
}

bool ccEnsureRx() {
  uint8_t marcState = 0;
  if (ccRead(kCcMarcState, marcState, true) && (marcState & 0x1F) == 0x0D) return true;
  ccRecoverRx(F("read5_requires_rx"));
  delay(2);
  if (!ccRead(kCcMarcState, marcState, true) || (marcState & 0x1F) != 0x0D) {
    ++experimentalTx.transportRejected;
    return false;
  }
  return true;
}
#endif

#if defined(CALORBRIDGE_ACTIVE_READS)
// This primitive is compiled only into the dedicated experimental build. It is
// intentionally not reachable from HTTP. A future serial test harness supplies
// the reviewed frame and bounded timing.
bool __attribute__((unused)) ccExperimentalTx(const uint8_t* frame, uint8_t length) {
  if (!experimentalTx.validate(frame, length)) {
    ++experimentalTx.transportRejected;
    return false;
  }

  uint8_t fifo[kMaxPacket + 1] = {};
  fifo[0] = length;
  memcpy(fifo + 1, frame, length);
  // TI specifies SFTX only in IDLE or TXFIFO_UNDERFLOW.  The receiver runs
  // continuously, so wait for the explicit RX -> IDLE transition rather than
  // racing SIDLE, SFTX and STX in one SPI sequence.
  if (!ccEnterIdleForTx() || !ccRawStrobe(kCcSftx)) {
    ++experimentalTx.transportRejected;
    ccRecoverRx(F("tx_idle_or_flush_failure"));
    return false;
  }
  uint8_t txBytesFlushed = 0;
  if (!ccRead(kCcTxBytes, txBytesFlushed, true) || (txBytesFlushed & 0x80) ||
      (txBytesFlushed & 0x7F) != 0 || !ccWriteBurst(kCcTxFifo, fifo, length + 1) ||
      !ccRawStrobe(kCcStx)) {
    ++experimentalTx.transportRejected;
    ccRecoverRx(F("tx_transport_failure"));
    return false;
  }
  uint8_t txBytesLoaded = 0;
  if (ccRead(kCcTxBytes, txBytesLoaded, true))
    experimentalTx.lastFifoLoaded = txBytesLoaded & 0x7F;

  const uint32_t started = millis();
  uint8_t marcState = 0;
  bool sawTx = false;
  while (millis() - started < 50) {
    if (!ccRead(kCcMarcState, marcState, true)) break;
    const uint8_t state = marcState & 0x1F;
    if (state == 0x13 || state == 0x14 || state == 0x15) sawTx = true;
    if (sawTx && state != 0x13 && state != 0x14 && state != 0x15) {
      experimentalTx.lastEndState = state;
      uint8_t txBytesA = 0;
      uint8_t txBytesB = 0;
      const bool bytesRead = ccRead(kCcTxBytes, txBytesA, true) &&
                             ccRead(kCcTxBytes, txBytesB, true);
      if (bytesRead) experimentalTx.lastFifoRemaining = txBytesB & 0x7F;
      // A TX FIFO underflow is a hardware error, not a successful packet.
      // TXBYTES is read twice as recommended by TI's CC1101 errata.
      if (!bytesRead || (txBytesA & 0x80) || (txBytesB & 0x80) || state == 0x16) {
        ++experimentalTx.fifoUnderflow;
        ++experimentalTx.transportRejected;
        ccRecoverRx(F("tx_fifo_underflow"));
        return false;
      }
      if ((txBytesA & 0x7F) == 0 && (txBytesB & 0x7F) == 0) ++experimentalTx.fifoDrained;
      ++experimentalTx.completed;
      ccStrobe(kCcSrx);
      return true;
    }
    delay(1);
  }
  ++experimentalTx.transportRejected;
  ccRecoverRx(F("tx_timeout"));
  return false;
}
#endif

#if defined(CALORBRIDGE_ACTIVE_READS)
bool startReadProbeRun() {
  if (!config.identityFilterEnabled) {
    Serial.println(F("{\"message_type\":\"read5_rejected\",\"reason\":\"identity_filter_required\"}"));
    return false;
  }
  if (readProbeRun.active) {
    Serial.println(F("{\"message_type\":\"read5_rejected\",\"reason\":\"already_running\"}"));
    return false;
  }
  if (!ccEnsureRx()) {
    Serial.println(F("{\"message_type\":\"read5_rejected\",\"reason\":\"radio_not_in_rx\"}"));
    return false;
  }
  readProbeRun = {};
  readProbeRun.active = true;
  // A controller startup sends 16/08 and 16/0C transport announcements and
  // repeats B509/29 reads at roughly 0.5 s intervals. Keep that observed
  // ordering: a receiver-side eBUS reply is not guaranteed to be RF-visible.
  Serial.println(F("{\"message_type\":\"read5_started\",\"probes\":5,\"bootstrap_frames\":2,\"copies_per_probe\":3}"));
  return true;
}

bool startB513ProbeRun() {
  if (!config.identityFilterEnabled || b513ProbeRun.active || readProbeRun.active || !ccEnsureRx()) return false;
  b513ProbeRun = {};
  b513ProbeRun.active = true;
  b513ProbeRun.acceptedAtStart = packetSignal.count;
  return true;
}

void serviceReadProbeRun() {
  if (!readProbeRun.active) return;
  const uint32_t now = millis();
  if (readProbeRun.waiting) {
    // Passive captures prove that the radio return path can complete in
    // 14–43 ms. But the archived display-side trace contains no RF response
    // for many B509/29 reads, so lack of one is diagnostic, not transport
    // failure: the receiver may have carried the operation onward on eBUS.
    if (now - readProbeRun.sentAt <= 250) return;
    ++readProbeRun.noRfReply;
    readProbeRun.waiting = false;
    Serial.printf("{\"message_type\":\"read5_no_rf_reply\",\"key\":\"%s\"}\n",
                  kReadProbes[readProbeRun.pendingIndex].key);
  }
  if (readProbeRun.index >= kReadProbeCount) {
    Serial.printf("{\"message_type\":\"read5_complete\",\"sent\":%u,\"rf_replies\":%u,\"no_rf_reply\":%u,\"transport_failures\":%u}\n",
                  readProbeRun.sent, readProbeRun.replies, readProbeRun.noRfReply,
                  readProbeRun.transportFailures);
    readProbeRun.active = false;
    return;
  }
  // The stored controller startup uses 0.45–0.55 s spacing for repeated
  // reads. 550 ms is deliberately on the conservative side.
  if (readProbeRun.sent && now - readProbeRun.sentAt < kActiveFrameGapMs) return;

  if (readProbeRun.bootstrapIndex < 2) {
    const uint8_t selector = readProbeRun.bootstrapIndex ? 0x0C : 0x08;
    const uint8_t frame[] = {
      0xB5, config.identity[0], config.identity[1], config.identity[2], config.identity[3],
      0x15, 0xB5, 0x16, selector, 0x01, selector
    };
    if (!ccEnsureRx() || !ccExperimentalTx(frame, sizeof(frame))) {
      ++readProbeRun.transportFailures;
      Serial.printf("{\"message_type\":\"read5_transport_failure\",\"phase\":\"bootstrap\",\"selector\":\"%02X\"}\n", selector);
    } else {
      ++readProbeRun.sent;
      readProbeRun.sentAt = now;
      Serial.printf("{\"message_type\":\"read5_bootstrap_sent\",\"selector\":\"%02X\"}\n", selector);
    }
    ++readProbeRun.bootstrapIndex;
    return;
  }

  const ReadProbe& probe = kReadProbes[readProbeRun.index];
  const uint8_t frame[] = {
    0xB5, config.identity[0], config.identity[1], config.identity[2], config.identity[3],
    0x15, 0xB5, 0x09, 0x29, 0x03, 0x29, probe.reg, probe.offset
  };
  if (!ccEnsureRx()) {
    ++readProbeRun.transportFailures;
    Serial.printf("{\"message_type\":\"read5_transport_failure\",\"key\":\"%s\",\"reason\":\"radio_not_in_rx\"}\n", probe.key);
    readProbeRun.copy = 0;
    ++readProbeRun.index;
    return;
  }
  registerLookup.arm(config.identity, probe.reg, probe.offset, now);
  if (!ccExperimentalTx(frame, sizeof(frame))) {
    registerLookup.pending = false;
    ++readProbeRun.transportFailures;
    Serial.printf("{\"message_type\":\"read5_transport_failure\",\"key\":\"%s\"}\n", probe.key);
    readProbeRun.copy = 0;
    ++readProbeRun.index;
    return;
  }
  ++readProbeRun.sent;
  readProbeRun.sentAt = now;
  readProbeRun.pendingIndex = readProbeRun.index;
  readProbeRun.waiting = true;
  Serial.printf("{\"message_type\":\"read5_sent\",\"key\":\"%s\",\"register\":\"%02X/%02X\",\"copy\":%u}\n",
                probe.key, probe.reg, probe.offset, readProbeRun.copy + 1);
  if (++readProbeRun.copy >= kReadProbeCopies) {
    readProbeRun.copy = 0;
    ++readProbeRun.index;
  }
}

void serviceB513ProbeRun() {
  if (!b513ProbeRun.active) return;
  const uint32_t now = millis();
  if ((b513ProbeRun.bootstrapIndex || b513ProbeRun.index) && now - b513ProbeRun.sentAt < kActiveFrameGapMs) return;
  if (b513ProbeRun.bootstrapIndex < 2) {
    const uint8_t selector = b513ProbeRun.bootstrapIndex ? 0x0C : 0x08;
    const uint8_t frame[] = {0xB5, config.identity[0], config.identity[1], config.identity[2], config.identity[3],
                             0x15, 0xB5, 0x16, selector, 0x01, selector};
    if (!ccExperimentalTx(frame, sizeof(frame))) ++b513ProbeRun.transportFailures; else ++b513ProbeRun.sent;
    b513ProbeRun.sentAt = now;
    ++b513ProbeRun.bootstrapIndex;
    return;
  }
  if (b513ProbeRun.index < kB513StartupProbeCount) {
    const B513StartupProbe& probe = kB513StartupProbes[b513ProbeRun.index++];
    const uint8_t frame[] = {0xB5, config.identity[0], config.identity[1], config.identity[2], config.identity[3],
                             probe.destination, 0xB5, 0x13, 0x04, 0x03, 0x04, probe.reg, probe.offset};
    if (!ccExperimentalTx(frame, sizeof(frame))) {
      ++b513ProbeRun.transportFailures;
    } else ++b513ProbeRun.sent;
    b513ProbeRun.sentAt = now;
    return;
  }
  b513ProbeRun.acceptedDuringWindow = packetSignal.count - b513ProbeRun.acceptedAtStart;
  b513ProbeRun.active = false;
}

void serviceSerialConsole() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') continue;
    if (c != '\n') {
      if (serialCommand.length() < 32) serialCommand += c;
      continue;
    }
    serialCommand.trim();
    if (serialCommand == "?") {
      Serial.printf("OTA password: %s\n", otaPassword.c_str());
    } else if (serialCommand == "TX READ5") {
      startReadProbeRun();
    } else if (serialCommand == "TX STATUS") {
      Serial.printf("{\"message_type\":\"read5_status\",\"active\":%s,\"sent\":%u,\"rf_replies\":%u,\"no_rf_reply\":%u,\"transport_failures\":%u}\n",
                    readProbeRun.active ? "true" : "false", readProbeRun.sent,
                    readProbeRun.replies, readProbeRun.noRfReply, readProbeRun.transportFailures);
    } else if (serialCommand.length()) {
      Serial.println(F("{\"message_type\":\"console_rejected\",\"reason\":\"unknown_command\"}"));
    }
    serialCommand = "";
  }
}
#else
void serviceSerialConsole() {
  while (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c == '?') Serial.printf("OTA password: %s\n", otaPassword.c_str());
  }
}
void serviceReadProbeRun() {}
#endif

bool ccInitialize() {
  if (!ccReset()) return false;
  const uint8_t registers[][2] = {
    // GDO0=0x07: assert only when a complete packet passes hardware CRC.
    // PKTCTRL1=0x0C: append RSSI/LQI and automatically flush failed CRC packets.
    {0x00,0x06},{0x02,0x07},{0x03,0x47},{0x06,0x3D},{0x07,0x0C},{0x08,0x45},
    {0x04,0xD3},{0x05,0x91},{0x09,0x00},{0x0A,0x00},{0x0B,0x08},{0x0C,ccFrequencyOffsetRegister()},
    // Measured from the stored HackRF captures: ~868.290 MHz center,
    // 38.593 kbaud. A 203 kHz RX filter leaves margin for crystal error and
    // deviation while the profile is being validated.
    {0x0D,0x21},{0x0E,0x65},{0x0F,0x51},{0x10,0x8A},{0x11,0x85},{0x12,0x13},
    {0x13,0x22},{0x14,0xF8},{0x15,0x35},{0x17,0x0C},{0x18,0x18},{0x19,0x16},
    {0x1A,0x6C},{0x1B,0x43},{0x1C,0x40},{0x1D,0x91},{0x21,0x56},{0x22,0x10},
    {0x23,0xE9},{0x24,0x2A},{0x25,0x00},{0x26,0x1F},{0x29,0x59},{0x2C,0x81},
    {0x2D,0x35},{0x2E,0x09}
  };
  for (const auto& item : registers)
    if (!ccWrite(item[0], item[1])) return false;
  if (!ccWrite(0x3E, kCcPaTable)) return false;
  if (!ccRead(0x3E, radioStats.paTableReadback)) return false;
  if (!ccStrobe(kCcScal)) return false;
  delay(2);
  if (!ccRead(0x30, radioStats.partnum, true)) return false;
  if (!ccRead(0x31, radioStats.version, true)) return false;
  radioStats.present = radioStats.version != 0x00 && radioStats.version != 0xFF;
  if (!ccStrobe(kCcSrx)) return false;
  return radioStats.present;
}

void IRAM_ATTR onPacketReady() {
  if (packetIrqPending != 0xFF) ++packetIrqPending;
  ++packetIrqTotal;
}

int16_t rssiToDbm(uint8_t rawRssi) {
  return rawRssi >= 128 ? (static_cast<int16_t>(rawRssi) - 256) / 2 - 74 : rawRssi / 2 - 74;
}

void sampleRssi() {
  if (millis() - lastRssiSampleMillis < kRssiSampleIntervalMs) return;
  lastRssiSampleMillis = millis();
  uint8_t rawRssi = 0;
  if (!ccRead(kCcRssi, rawRssi, true)) return;
  radioStats.rssiDbm = rssiToDbm(rawRssi);
  if (radioStats.rssiDbm > radioStats.peakRssiDbm) radioStats.peakRssiDbm = radioStats.rssiDbm;
  ++radioStats.rssiSamples;
}

int findFieldByKey(const char* key) {
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i)
    if (strcmp(calorbridge::kFieldDefinitions[i].key, key) == 0) return static_cast<int>(i);
  return -1;
}

int findFieldByRegister(uint8_t reg, uint8_t offset) {
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
    const auto& field = calorbridge::kFieldDefinitions[i];
    if (field.register_address == reg && field.offset == offset) return static_cast<int>(i);
  }
  return -1;
}

String stateValueJson(const FieldState& state) {
  if (!state.available) return "null";
  if (state.isBoolean) return state.booleanValue ? "true" : "false";
  if (state.text.length()) return "\"" + jsonEscape(state.text) + "\"";
  return String(state.number, 2);
}

String stateContractJson(size_t index) {
  const auto& field = calorbridge::kFieldDefinitions[index];
  const auto& state = states[index];
  String json = "{\"value\":" + stateValueJson(state);
  json += ",\"unit\":";
  json += field.unit ? "\"" + String(field.unit) + "\"" : "null";
  const bool fresh = state.available && millis() - state.updatedMillis <= kFieldStaleAfterMs;
  json += ",\"quality\":\"" + String(!state.available ? "not_observed" : fresh ? state.quality : "stale") + "\"";
  json += ",\"source\":\"rf\",\"updated_at\":null,\"age_s\":";
  json += state.available ? String((millis() - state.updatedMillis) / 1000) : "null";
  json += ",\"register_mentions\":" + String(registerMentions[index]);
  if (state.rawHex.length() && !(field.flags & calorbridge::kSensitive))
    json += ",\"raw_hex\":\"" + state.rawHex + "\"";
  json += "}";
  return json;
}

String topicRoot() {
  String base = config.mqttBaseTopic[0] ? config.mqttBaseTopic : "vaillant470f";
  if (base.endsWith("/")) base.remove(base.length() - 1);
  return base + "/" + String(config.deviceName);
}

void emitState(size_t index) {
  const auto& field = calorbridge::kFieldDefinitions[index];
  const String payload = stateContractJson(index);
  const String topic = topicRoot() + "/field/" + field.key + "/state";
  String envelope = "{\"message_type\":\"state\",\"field_key\":\"" + String(field.key);
  envelope += "\",\"topic\":\"" + topic + "\",\"mqtt_publish_enabled\":";
  envelope += (field.flags & calorbridge::kMqttDefault) ? "true" : "false";
  envelope += ",\"retain\":true,\"qos\":0,\"payload\":" + payload + "}";
  Serial.println(envelope);  // NDJSON contract stream.
  if (mqttClient.connected() && (field.flags & calorbridge::kMqttDefault))
    mqttClient.publish(topic.c_str(), payload.c_str(), config.mqttRetain);
}

void publishState(size_t index) {
  pendingStatePublish[index] = true;
}

void markStateUpdate() {
  ++stateRevision;
  // Keep zero reserved as the pre-observation value for polling clients.
  if (!stateRevision) ++stateRevision;
  lastStateUpdateMillis = millis();
}

void serviceStatePublishing() {
  if (packetQueueCount || digitalRead(kGdo0) == HIGH) return;
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
    if (!pendingStatePublish[i]) continue;
    pendingStatePublish[i] = false;
    emitState(i);
    return;
  }
}

void setNumericState(int index, double value, const uint8_t* raw, uint8_t rawLength, const char* quality) {
  if (index < 0) return;
  FieldState* entry = states.acquire(index); if (!entry) return;
  FieldState& state = *entry;
  state.available = true; state.isBoolean = false; state.number = value; state.text = "";
  state.rawHex = hexBytes(raw, rawLength); state.quality = quality; state.updatedMillis = millis();
  markStateUpdate();
  publishState(static_cast<size_t>(index));
}

void setBooleanState(int index, bool value, const uint8_t* raw, uint8_t rawLength, const char* quality) {
  if (index < 0) return;
  FieldState* entry = states.acquire(index); if (!entry) return;
  FieldState& state = *entry;
  state.available = true; state.isBoolean = true; state.booleanValue = value; state.text = "";
  state.rawHex = hexBytes(raw, rawLength); state.quality = quality; state.updatedMillis = millis();
  markStateUpdate();
  publishState(static_cast<size_t>(index));
}

void setTextState(int index, const uint8_t* raw, uint8_t rawLength, const char* quality = "confirmed_mapping",
                  const uint8_t* source = nullptr, uint8_t sourceLength = 0) {
  if (index < 0) return;
  String text;
  for (uint8_t i = 0; i < rawLength && raw[i]; ++i)
    if (raw[i] >= 0x20 && raw[i] <= 0x7E) text += static_cast<char>(raw[i]);
  text.trim();
  FieldState* entry = states.acquire(index); if (!entry) return;
  FieldState& state = *entry;
  state.available = true; state.isBoolean = false; state.text = text;
  state.rawHex = source ? hexBytes(source, sourceLength) : hexBytes(raw, rawLength);
  state.quality = quality; state.updatedMillis = millis();
  markStateUpdate();
  publishState(static_cast<size_t>(index));
}

void observeIdentity(const uint8_t id[4]) {
  for (uint8_t i = 0; i < observedIdentityCount; ++i) {
    if (memcmp(observedIdentities[i], id, 4) == 0) { observedCounts[i]++; return; }
  }
  if (observedIdentityCount < kMaxIdentities) {
    memcpy(observedIdentities[observedIdentityCount], id, 4);
    observedCounts[observedIdentityCount++] = 1;
  }
}

String displaySuggestion() {
  return detectedDisplay.seen && !detectedDisplay.ambiguous ? hexBytes(detectedDisplay.id, 4) : String();
}

String filterStatus() {
  if (config.identityFilterEnabled) return "RF filter ON &middot; " + hexBytes(config.identity, 4);
  if (detectedDisplay.ambiguous) return F("RF filter OFF &middot; Multiple displays");
  if (detectedDisplay.seen) return "RF filter OFF &middot; Detected " + hexBytes(detectedDisplay.id, 4);
  return F("RF filter OFF &middot; Listening for display");
}

int32_t signedLe24(const uint8_t* data) {
  int32_t value = data[0] | (static_cast<int32_t>(data[1]) << 8) | (static_cast<int32_t>(data[2]) << 16);
  if (value & 0x800000) value |= 0xFF000000;
  return value;
}

const char* b516Semantic(uint8_t selector) {
  if (selector == 0x00) return "public_broadcast_datetime";
  if (selector == 0x01) return "public_broadcast_outside_temperature";
  return "unknown_rf_extension";
}

B516Group* observeB516(const uint8_t identity[4], uint8_t destination,
                       uint8_t selector, uint8_t declaredCount,
                       const uint8_t* data, uint8_t dataLength) {
  B516Group* group = nullptr;
  for (uint8_t i = 0; i < b516GroupCount; ++i) {
    if (b516Groups[i].destination == destination && b516Groups[i].selector == selector &&
        memcmp(b516Groups[i].identity, identity, 4) == 0) {
      group = &b516Groups[i];
      break;
    }
  }
  if (!group && b516GroupCount < kB516GroupDepth) {
    group = &b516Groups[b516GroupCount++];
    group->used = true;
    memcpy(group->identity, identity, 4);
    group->destination = destination;
    group->selector = selector;
    group->firstMillis = millis();
  }
  if (!group) return nullptr;

  const uint8_t storedLength = min(dataLength, kB516DataMax);
  bool anyChanged = false;
  memset(group->changed, 0, sizeof(group->changed));
  if (group->count) {
    const uint8_t compareLength = max(group->dataLength, storedLength);
    for (uint8_t i = 0; i < compareLength; ++i) {
      const bool changed = i >= group->dataLength || i >= storedLength || group->data[i] != data[i];
      group->changed[i] = changed ? 1 : 0;
      anyChanged |= changed;
    }
  }
  if (anyChanged) ++group->changeCount;
  group->declaredCount = declaredCount;
  group->dataLength = storedLength;
  memcpy(group->data, data, storedLength);
  group->lastMillis = millis();
  ++group->count;
  return group;
}

void decodeB516(const uint8_t identity[4], uint8_t destination,
                const uint8_t* body, uint8_t bodyLength) {
  if (bodyLength < 3 || body[0] != 0x16) return;
  const uint8_t selector = body[1];
  const uint8_t declaredCount = body[2];
  const uint8_t available = bodyLength - 3;
  const bool reply = calorbridge::replyShape(identity[3],destination,selector,declaredCount);
  if (available != declaredCount || !declaredCount || (!reply && body[3] != selector)) {
    Serial.printf("{\"message_type\":\"rf_b516_malformed\",\"firmware_version\":\"%s\",\"identity\":\"%s\",\"destination\":\"%02X\",\"selector\":\"%02X\",\"declared_count\":%u,\"available\":%u}\n",
                  kFirmwareVersion, hexBytes(identity, 4).c_str(), destination,
                  selector, declaredCount, available);
    return;
  }

  const uint8_t* data = body + 3;
  B516Group* group = observeB516(identity, destination, selector, declaredCount,
                                  data, declaredCount);
  String changedOffsets = "[";
  if (group) {
    bool first = true;
    for (uint8_t i = 0; i < group->dataLength; ++i) {
      if (!group->changed[i]) continue;
      if (!first) changedOffsets += ',';
      changedOffsets += String(i);
      first = false;
    }
  }
  changedOffsets += ']';
  Serial.printf("{\"message_type\":\"rf_b516\",\"firmware_version\":\"%s\",\"identity\":\"%s\",\"destination\":\"%02X\",\"selector\":\"%02X\",\"declared_count\":%u,\"data_hex\":\"%s\",\"semantic\":\"%s\",\"changed_offsets\":%s}\n",
                kFirmwareVersion, hexBytes(identity, 4).c_str(), destination,
                selector, declaredCount, hexBytes(data, declaredCount).c_str(),
                b516Semantic(selector), changedOffsets.c_str());

  // Public ebusd mapping: B5 16/01 is temp2, a signed D2B value with the
  // selector byte followed by little-endian 1/256 degree C. It is only
  // accepted when the complete documented three-byte payload is present.
  double candidate;
  if (calorbridge::replyTemperatureCandidate(identity[3], destination, selector, data, declaredCount, candidate))
    setNumericState(findFieldByKey("rf_b516_0c_temperature_candidate"), candidate, data + 1, 2, "candidate_value");
  calorbridge::PacketClock clock;
  if ((reply && selector == 8 && calorbridge::decodeReplyClock(data,declaredCount,clock)) ||
      (!reply && calorbridge::decodePacketClock(destination,data,declaredCount,clock))) {
    setTextState(findFieldByKey("rf_clock_date"),reinterpret_cast<const uint8_t*>(clock.date),10);
    setTextState(findFieldByKey("rf_clock_time"),reinterpret_cast<const uint8_t*>(clock.time),strlen(clock.time));
  }
  if (selector == 2 && calorbridge::weatherCandidate(destination, data, declaredCount, candidate))
    setNumericState(findFieldByKey("rf_b516_02_weather_candidate"), candidate, data + 9, 2, "candidate_value");
  if (destination == 0xfe && selector == 0x01 && declaredCount == 3 && (data[1] != 0 || data[2] != 0x80)) {
    const int16_t raw = static_cast<int16_t>(data[1] | (static_cast<uint16_t>(data[2]) << 8));
    setNumericState(findFieldByKey("rf_b516_01_outside_temp"), raw / 256.0,
                    data + 1, 2, "public_mapping_observed");
  }

  // Preserve the two historical raw candidates for capture compatibility;
  // they are diagnostics, not decoded temperatures or setpoints.
  if (selector == 0x05 && declaredCount == 4 && data[0] == 0x05)
    setNumericState(findFieldByKey("rf_compact_1605_candidate"), signedLe24(data + 1),
                    data + 1, 3, "candidate_value");
  else if (selector == 0x09 && declaredCount == 4 && data[0] == 0x09)
    setNumericState(findFieldByKey("rf_compact_1609_candidate"), signedLe24(data + 1),
                    data + 1, 3, "candidate_value");
}

void applyRegisterValue(uint8_t reg, uint8_t offset, const uint8_t* data, uint8_t dataLength, bool fromReply = false, bool replyOnly = false, const char* qualityOverride = nullptr) {
  const int index = findFieldByRegister(reg, offset);
  if (index < 0 || dataLength == 0) return;
  const char* type = calorbridge::kFieldDefinitions[index].value_type;
  if (!type) return;
  if (replyOnly && !(calorbridge::kFieldDefinitions[index].flags & calorbridge::kVerifiedReply)) return;
  const char* quality = qualityOverride ? qualityOverride : (replyOnly ? "reply_only" : "confirmed_mapping");
  if (calorbridge::kFieldDefinitions[index].flags & calorbridge::kSensitive) return;
  if (fromReply && !(dataLength == 1 && (!strcmp(type, "UCH") || !strcmp(type, "onoff") ||
      !strcmp(type, "yesno") || !strcmp(type, "calibrations"))) &&
      !(dataLength == 11 && !strcmp(type, "hcname"))) return;
  if ((strcmp(type,"date")==0 || strcmp(type,"time")==0) && dataLength==3) {
    char buf[12];
    if (strcmp(type,"date")==0) {
      if (!data[0] || data[0]>31 || !data[1] || data[1]>12 || data[2]>99) return;
      snprintf(buf,sizeof(buf),"%04u-%02u-%02u",2000+data[2],data[1],data[0]);
    } else {
      if (data[0]>59 || data[1]>59 || data[2]>23) return;
      snprintf(buf,sizeof(buf),"%02u:%02u:%02u",data[2],data[1],data[0]);
    }
    setTextState(index,reinterpret_cast<const uint8_t*>(buf),strlen(buf));
  } else if (dataLength==1 && (!strcmp(type,"calibrations") || !strcmp(type,"temps")) && data[0]!=0x80)
    setNumericState(index,static_cast<int8_t>(data[0]) / (!strcmp(type,"calibrations") ? 2.0 : 1.0),data,1,quality);
  else if (dataLength==2 && (!strcmp(type,"UIN") || !strcmp(type,"curve")) && (data[0]!=255 || data[1]!=255))
    setNumericState(index,(data[0]+256u*data[1]) / (!strcmp(type,"curve") ? 100.0 : 1.0),data,2,quality);
  else if (dataLength==1 && data[0]!=255 && (!strcmp(type,"UCH") || !strcmp(type,"hwcmode7") || !strcmp(type,"hours") || !strcmp(type,"minutes0") || !strcmp(type,"bday")))
    setNumericState(index, data[0], data, dataLength, quality);
  else if (dataLength==1 && data[0]!=255 && (!strcmp(type,"temp1") || !strcmp(type,"D1C") || !strcmp(type,"calibration1")))
    setNumericState(index, data[0] / 2.0, data, dataLength, quality);
  else if (strcmp(type, "temp") == 0 && dataLength >= 2) {
    const int16_t raw = static_cast<int16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8));
    setNumericState(index, raw / 16.0, data, dataLength, quality);
  } else if (strcmp(type, "tempsensor") == 0 && dataLength >= 3) {
    const int16_t raw = static_cast<int16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8));
    setNumericState(index, raw / 16.0, data, dataLength, data[2] == 0 ? "confirmed_mapping" : "sensor_state_warning");
  }
  else if (dataLength==1 && data[0]<=1 && (strcmp(type, "yesno") == 0 || strcmp(type, "onoff") == 0))
    setBooleanState(index, data[0] != 0, data, dataLength, quality);
  else if (strcmp(type, "STR") == 0 || strcmp(type, "hcname") == 0)
    setTextState(index, data, dataLength, quality);
}

uint8_t b513ScalarLength(const char* type) {
  // A B5 13 response carries an eight-byte vendor block. Only its leading
  // value belongs to the requested register. Do not infer the trailing bytes.
  if (!type || !strcmp(type, "time") || !strcmp(type, "date") ||
      !strcmp(type, "tempsensor") || !strcmp(type, "STR") || !strcmp(type, "hcname")) return 0;
  if (!strcmp(type, "UIN") || !strcmp(type, "curve") || !strcmp(type, "temp")) return 2;
  if (!strcmp(type, "UCH") || !strcmp(type, "hwcmode7") || !strcmp(type, "hours") ||
      !strcmp(type, "minutes0") || !strcmp(type, "bday") || !strcmp(type, "temp1") ||
      !strcmp(type, "D1C") || !strcmp(type, "calibration1") || !strcmp(type, "calibrations") ||
      !strcmp(type, "temps") || !strcmp(type, "yesno") || !strcmp(type, "onoff")) return 1;
  return 0;
}

void decodeB513Reply(const uint8_t* body, uint8_t bodyLength) {
  if (!calorbridge::b513RegisterReply(body, bodyLength)) return;
  const uint8_t reg = body[3], offset = body[4];
  const int index = findFieldByRegister(reg, offset);
  if (index < 0) return;
  ++registerMentions[index];
  const uint8_t scalarLength = b513ScalarLength(calorbridge::kFieldDefinitions[index].value_type);
  if (!scalarLength || bodyLength < 5 + scalarLength) return;
  applyRegisterValue(reg, offset, body + 5, scalarLength, false, false, "observed_b513_reply");
}

void decodePayload(const RadioPacket& packet) {
  const uint8_t* payload = packet.data;
  const uint8_t length = packet.length;
  const uint32_t receivedMs = packet.receivedMillis;
  if (length < 10 || payload[0] != 0xB5 || payload[6] != 0xB5) return;
  const uint8_t* identity = payload + 1;
  const uint8_t* body = payload + 7;
  const uint8_t bodyLength = length - 7;
  observeIdentity(identity);
  detectedDisplay.observe(identity, payload[5], body, bodyLength);
  // Keep identity filtering separate from RSSI accounting. This makes the
  // filter decision inspectable and avoids hiding an accepted-frame counter
  // behind a combined helper.
  const bool selectedSource = memcmp(config.identity, identity, 4) == 0;
  const bool selectedDestination = memcmp(config.identity, identity, 3) == 0 &&
                                   config.identity[3] == payload[5];
  const bool selectedLink = !config.identityFilterEnabled || selectedSource || selectedDestination;
  if (!selectedLink) {
    ++radioStats.filtered;
    return;
  }
  ++radioStats.filterAccepted;
  packetSignal.record(rssiToDbm(packet.rawRssi));
  if (registerLookup.observe(identity, payload[5], body, bodyLength, receivedMs)) {
    applyRegisterValue(body[3], body[4], body + 5, bodyLength - 5, true);
#if defined(CALORBRIDGE_ACTIVE_READS)
    if (readProbeRun.active && readProbeRun.waiting &&
        body[3] == kReadProbes[readProbeRun.pendingIndex].reg &&
        body[4] == kReadProbes[readProbeRun.pendingIndex].offset) {
      ++readProbeRun.replies;
      readProbeRun.waiting = false;
      Serial.printf("{\"message_type\":\"read5_reply\",\"key\":\"%s\"}\n",
                    kReadProbes[readProbeRun.pendingIndex].key);
    }
#endif
    return;
  }
  if (registerLookup.standalone(identity, payload[5], body, bodyLength, receivedMs)) {
    applyRegisterValue(body[3], body[4], body + 5, bodyLength - 5, true, true);
    return;
  }
  if (identity[3] == 0x26 && payload[5] != 0x26 && bodyLength == 10 &&
      body[0] == 4 && body[1] == 2 && body[2] == 7) {
    char slots[40];
    for (unsigned i = 0; i < 6; ++i) {
      const unsigned ticks = body[3+i];
      if (ticks > 144) return;
      snprintf(slots + i*6, sizeof(slots)-i*6, "%02u:%02u%c", ticks/6, (ticks%6)*10,
               i == 5 ? '\0' : i % 2 ? '/' : '-');
    }
    setTextState(findFieldByKey("rf_b504_02_schedule_candidate"),
                 reinterpret_cast<const uint8_t*>(slots),strlen(slots),"candidate_value",body+3,7);
    return;
  }
  if (calorbridge::b513RegisterReply(body, bodyLength))
    decodeB513Reply(body, bodyLength);
  else if (body[0] == 0x16)
    decodeB516(identity, payload[5], body, bodyLength);
  else if (calorbridge::registerMention(payload[5], body, bodyLength)) {
    const int i=findFieldByRegister(body[4],body[5]);
    if(i>=0) ++registerMentions[i];
  } else if (calorbridge::registerWrite(body, bodyLength))
    applyRegisterValue(body[4], body[5], body + 6, bodyLength - 6);
}

bool takePacketInterrupt() {
  bool pending = false;
  noInterrupts();
  if (packetIrqPending) {
    --packetIrqPending;
    pending = true;
  }
  radioStats.packetInterrupts = packetIrqTotal;
  interrupts();
  return pending;
}

bool enqueuePacket(const uint8_t* data, uint8_t length, uint8_t rawRssi,
                   uint8_t lqi, int8_t frequencyEstimate) {
  if (packetQueueCount >= kPacketQueueDepth) {
    ++radioStats.queueOverflow;
    return false;
  }
  RadioPacket& packet = packetQueue[packetQueueTail];
  packet.length = length;
  memcpy(packet.data, data, length);
  packet.rawRssi = rawRssi;
  packet.lqi = lqi;
  packet.frequencyEstimate = frequencyEstimate;
  packet.receivedMillis = millis();
  packetQueueTail = (packetQueueTail + 1) % kPacketQueueDepth;
  ++packetQueueCount;
  return true;
}

void drainRadioPacket() {
  uint8_t rxStatus = 0;
  if (!ccRead(kCcRxBytes, rxStatus, true)) return;
  if (rxStatus & 0x80) {
    ++radioStats.fifoOverflow;
    ccRecoverRx(F("fifo_overflow"));
    return;
  }
  const uint8_t available = rxStatus & 0x7F;
  if (available < 4) {
    ccRecoverRx(F("short_fifo"));
    return;
  }

  uint8_t length = 0;
  if (!ccReadBurst(kCcRxFifo, &length, 1)) return;
  if (length == 0 || length > kMaxPacket || available < static_cast<uint8_t>(length + 3)) {
    ++radioStats.crcRejected;
    ccRecoverRx(F("invalid_length"));
    return;
  }

  uint8_t data[kMaxPacket + 2];
  if (!ccReadBurst(kCcRxFifo, data, length + 2)) {
    ccRecoverRx(F("payload_spi_failure"));
    return;
  }
  const uint8_t rawRssi = data[length];
  const uint8_t lqi = data[length + 1] & 0x7F;
  const bool crcOk = (data[length + 1] & 0x80) != 0;
  if (!crcOk) {
    // This is unexpected because GDO0 only asserts for CRC-valid packets and
    // PKTCTRL1 automatically flushes failed packets.
    ++radioStats.crcRejected;
    return;
  }

  uint8_t rawFrequencyEstimate = 0;
  ccRead(kCcFreqEst, rawFrequencyEstimate, true);
  radioStats.rssiDbm = rssiToDbm(rawRssi);
  if (radioStats.rssiDbm > radioStats.peakRssiDbm) radioStats.peakRssiDbm = radioStats.rssiDbm;
  radioStats.frequencyEstimate = static_cast<int8_t>(rawFrequencyEstimate);
  ++radioStats.crcValid;
  radioStats.lastPacketMillis = millis();
  enqueuePacket(data, length, rawRssi, lqi, radioStats.frequencyEstimate);
  // MCSM1 keeps the CC1101 in RX. Do not issue SIDLE/SFRX/SRX here: that
  // creates blind time, flushes a following packet, and triggers calibration.
}

void serviceRadio() {
  // Catch a packet whose rising edge occurred just before interrupt attach or
  // while interrupts were briefly masked. GDO0 remains high until FIFO read.
  if (digitalRead(kGdo0) == HIGH) {
    noInterrupts();
    if (packetIrqPending == 0) packetIrqPending = 1;
    interrupts();
  }
  uint8_t serviced = 0;
  while (serviced < kPacketQueueDepth && takePacketInterrupt()) {
    drainRadioPacket();
    ++serviced;
  }
}

void processQueuedPacket() {
  if (!packetQueueCount) return;
  RadioPacket packet = packetQueue[packetQueueHead];
  packetQueueHead = (packetQueueHead + 1) % kPacketQueueDepth;
  --packetQueueCount;
  packetHistory[packetHistoryHead] = packet;
  packetHistoryHead = (packetHistoryHead + 1) % kPacketHistoryDepth;
  if (packetHistoryCount < kPacketHistoryDepth) ++packetHistoryCount;
  ++packetHistoryTotal;

  const uint8_t familyKeyLength = min(packet.length, kPacketFamilyKeyLength);
  PacketFamily* family = nullptr;
  for (uint8_t i = 0; i < packetFamilyCount; ++i) {
    if (packetFamilies[i].keyLength == familyKeyLength &&
        memcmp(packetFamilies[i].key, packet.data, familyKeyLength) == 0) {
      family = &packetFamilies[i];
      break;
    }
  }
  if (!family && packetFamilyCount < kPacketFamilyDepth) {
    family = &packetFamilies[packetFamilyCount++];
    family->used = true;
    family->keyLength = familyKeyLength;
    memcpy(family->key, packet.data, familyKeyLength);
    family->firstMillis = packet.receivedMillis;
  }
  if (family) {
    family->last = packet;
    family->lastMillis = packet.receivedMillis;
    ++family->count;
  }
  radioStats.lastRaw = packetHistoryHex(packet, true);
  Serial.printf("{\"message_type\":\"rf_packet\",\"firmware_version\":\"%s\",\"received_ms\":%lu,\"rssi_dbm\":%d,\"lqi\":%u,\"frequency_estimate\":%d,\"raw_hex\":\"%s\"}\n",
                kFirmwareVersion, static_cast<unsigned long>(packet.receivedMillis),
                rssiToDbm(packet.rawRssi), packet.lqi, packet.frequencyEstimate,
                hexBytes(packet.data, packet.length).c_str());
  decodePayload(packet);
}

String pageHeader(const char* title) {
  String out = F("<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>");
  out.reserve(1536);
  out += "<title>" + String(title) + "</title><style>body{margin:0;background:#f2f5f8;color:#17324d;font:15px system-ui}header{background:#063b67;color:white;padding:18px 5%;display:flex;justify-content:space-between;align-items:center;gap:8px 18px;flex-wrap:wrap}header nav{display:flex;flex-wrap:wrap;gap:6px 16px}nav a{color:white;text-decoration:none}.wrap{max-width:1100px;margin:24px auto;padding:0 16px}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(230px,1fr));gap:16px}.card{background:white;border-radius:12px;padding:18px;box-shadow:0 2px 10px #1232}.value{font-size:30px;font-weight:700;color:#0878be}.pill{display:inline-block;padding:5px 10px;border-radius:20px;background:#d9edf8;margin:3px}.ok{background:#d9f4e3}.warn{background:#ffe9b8}table{width:100%;border-collapse:collapse}th,td{text-align:left;padding:9px;border-bottom:1px solid #dfe7ed}input,select{width:100%;box-sizing:border-box;padding:9px;margin:5px 0 12px;border:1px solid #aac;border-radius:6px;background:white}label{font-weight:600}button{background:#0878be;color:white;border:0;border-radius:7px;padding:10px 18px;margin:4px 0 12px}code{word-break:break-all}.muted{color:#60788c}</style></head><body><header><b>CalorBridge 470f</b><nav><a href='/'>Dashboard</a><a href='/values'>All values</a><a href='/setup'>Setup</a><a href='/hardware'>Hardware</a></nav></header><main class='wrap'>";
  out.replace("CalorBridge 470f</b>", "CalorBridge 470f v" + String(kFirmwareVersion) + "</b>");
  String signal = String(packetSignal.count) + (packetSignal.count == 1 ? " packet" : " packets");
  signal += " &middot; Avg RSSI ";
  signal += packetSignal.samples ? String(packetSignal.averageDbm()) + " dBm" : String("&mdash;");
  out.replace("</b><nav>", "</b><a href='/setup#rf-filter' style='color:white'>" + filterStatus() +
              "</a><span title='Mean of up to 8 CRC-valid Vaillant packets accepted by the current filter'>" + signal + "</span><nav>");
  return out;
}

String pageFooter() { return F("</main></body></html>"); }

// Keep the current view visible through transient Wi-Fi failures.
String livePageFooter() {
  return F(R"HTML(</main><script>
let lastRender = performance.now();
async function refreshView() {
  try {
    if (document.hidden) return;
    const main = document.querySelector('main');
    if (performance.now() - lastRender < 60000) {
      const status = await fetch('/api/v1/rf-count', {cache:'no-store'});
      if (!status.ok || (await status.text()) === main.dataset.packets) return;
    }
    const response = await fetch(location.pathname, {cache:'no-store'});
    if (!response.ok) return;
    const page = new DOMParser().parseFromString(await response.text(), 'text/html');
    const next = page.querySelector('main[data-packets]');
    if (!next || !page.querySelector('header')) return;
    if (main.querySelector('details[open]') && next.querySelector('details'))
      next.querySelector('details').open = true;
    document.querySelector('header').replaceWith(page.querySelector('header'));
    main.replaceWith(next);
    lastRender = performance.now();
  } catch {
    // The next check retries with the last successful view still on screen.
  } finally {
    setTimeout(refreshView, 15000);
  }
}
setTimeout(refreshView, 15000);
</script></body></html>)HTML");
}

String livePageHeader(const char* title) {
  String out = pageHeader(title);
  out.replace("<main class='wrap'>", "<main class='wrap' data-packets='" +
              String(packetSignal.count) + "'>");
  return out;
}

void flushHtml(String& out) {
  server.sendContent(out);
  out = "";
}

void handleRoot() {
  if (!server.chunkedResponseModeStart(200,"text/html")) { server.send(505); return; }
  String out = livePageHeader("CalorBridge 470f");
  out += "<p><span class='pill ";
  out += radioStats.present ? "ok'>RF receiver" : "warn'>RF unavailable";
  out += "</span><span class='pill ";
  out += WiFi.status() == WL_CONNECTED ? "ok'>Wi-Fi" : "warn'>Setup AP";
  out += "</span><span class='pill ";
  out += mqttClient.connected() ? "ok'>MQTT" : "warn'>MQTT offline";
  out += "</span><span class='pill ok'>RX only</span></p><div class='grid'>";
  flushHtml(out);
  const int outside = findFieldByKey("reg_62_00_outside_temp");
  const int broadcastOutside = findFieldByKey("rf_b516_01_outside_temp");
  const int compact1605 = findFieldByKey("rf_compact_1605_candidate");
  const int compact1609 = findFieldByKey("rf_compact_1609_candidate");
  const int weather = findFieldByKey("rf_b516_02_weather_candidate");
  const int replyTemp = findFieldByKey("rf_b516_0c_temperature_candidate");
  int latest = -1;
  const auto now = millis();
  for (int i : {outside, broadcastOutside, weather})
    if (i >= 0 && states[i].available &&
        (latest < 0 || now - states[i].updatedMillis < now - states[latest].updatedMillis)) latest = i;
  out += "<section class='card'><h3>Outside temperature</h3>";
  if (latest >= 0) {
    const auto age = now - states[latest].updatedMillis;
    out += "<div class='value'>" + String(states[latest].number, 2) + " &deg;C</div><p>";
    out += latest == weather ? "B5 16/02 candidate" : latest == outside ? "Register 0x62" : "B5 16/01 broadcast";
    out += " &middot; " + String(age / 1000) + " s ago";
    if (age > kFieldStaleAfterMs) out += " (stale)";
    out += "</p>";
  } else out += "<p>Waiting for a weather packet since boot.</p>";
  if (replyTemp >= 0 && states[replyTemp].available)
    out += "<p>B5 16/0C reply candidate: " + String(states[replyTemp].number, 2) +
           " &deg;C &middot; " + String((now - states[replyTemp].updatedMillis)/1000) + " s ago</p>";
  out += "</section>";
  flushHtml(out);
  const int clockTime=findFieldByKey("rf_clock_time"), clockDate=findFieldByKey("rf_clock_date");
  out += "<section class='card'><h3>Last radio timestamp</h3>";
  if (clockTime >= 0 && clockDate >= 0 && states[clockTime].available)
    out += states[clockDate].text + " " + states[clockTime].text;
  else out += "Waiting for a clock packet";
  out += "</section>";
  flushHtml(out);
  out += "<section class='card'><h3>Compact 16/05 candidate</h3><div class='value'>" + String(compact1605 >= 0 && states[compact1605].available ? String(states[compact1605].number, 0) : "Not observed") + "</div><p>Raw diagnostic value; not a temperature.</p></section>";
  out += "<section class='card'><h3>Compact 16/09 candidate</h3><div class='value'>" + String(compact1609 >= 0 && states[compact1609].available ? String(states[compact1609].number, 0) : "Not observed") + "</div><p>Raw diagnostic value; not a setpoint.</p></section>";
  out += "<section class='card'><h3>B5 16 groups</h3><div class='value'>" + String(b516GroupCount) + "</div><p>Every selector is retained, including unknown 02/05/09 groups.</p></section>";
  out += "<section class='card'><h3>Observed RF sources</h3>";
  for (uint8_t i = 0; i < observedIdentityCount; ++i)
    out += "<p><code>" + hexBytes(observedIdentities[i], 4) + "</code> &middot; " + String(observedCounts[i]) + " packets</p>";
  if (!observedIdentityCount) out += "<p>Waiting for a packet.</p>";
  out += "</section></div>";
  out += livePageFooter(); flushHtml(out); server.chunkedResponseFinalize();
}

void handleValues() {
  if (!server.chunkedResponseModeStart(200,"text/html")) { server.send(505); return; }
  String out = livePageHeader("All values");
  unsigned visible = 0, populated = 0;
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
    if (calorbridge::kFieldDefinitions[i].flags & calorbridge::kSensitive) continue;
    ++visible;
    if (states[i].available) ++populated;
  }
  const bool showPending = server.hasArg("pending");
  out += "<section class='card'><h2>Received since boot (" + String(populated) +
         "/" + String(visible) + ")</h2>";
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += "<p>Request the fixed configuration reads observed when the 470f starts. This runs 22 captured B5 13/04 reads plus two transport announcements; it cannot write a setting or submit a custom register.</p>";
  if (server.arg("get_values") == "started") out += "<p class='pill ok'>Reading values; this page refreshes as replies arrive.</p>";
  out += "<form method='post' action='/active-b513'><button>Get values</button>";
  out += activeSessionAuthorized() ? "<span class='muted'> Local active control unlocked for this browser.</span>" :
           "<a class='muted' href='/setup#active-requests'> Unlock active requests</a>";
  out += "</form>";
#endif
  if (!showPending && visible > populated)
    out += "<p class='muted'>Showing received values only. <a href='/values?pending=1'>Show " +
           String(visible - populated) + " fields awaiting data</a>.</p>";
  flushHtml(out);
  for (unsigned pass = 0; pass < (showPending ? 2 : 1); ++pass) {
    if (pass) out += "<details><summary>Fields awaiting data (" + String(visible - populated) + ")</summary>";
    out += "<table><tr><th>Field</th><th>Value</th><th>Quality</th><th>Register</th></tr>";
    for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
      const auto& f = calorbridge::kFieldDefinitions[i]; const auto& s = states[i];
      if ((f.flags & calorbridge::kSensitive) || s.available != (pass == 0)) continue;
      if (out.length()>900) {server.sendContent(out); out=""; serviceRadio();}
      out += "<tr><td>" + String(f.model ? f.model : f.key) + "</td><td>";
      if (s.available) out += htmlEscape(s.text.length() ? s.text : stateValueJson(s));
      if (f.unit && s.available) out += " " + String(f.unit);
      out += "</td><td>" + String(s.available ? s.quality : registerMentions[i] ? "register seen, awaiting value" : "not observed") + "</td><td>";
      out += f.register_address >= 0 ? "0x" + String(f.register_address, HEX) + "/" + String(f.offset) : "RF";
      out += "</td></tr>";
    }
    out += "</table>";
    if (pass) out += "</details>";
  }
  out += "</section><section class='card'><h2>Observed B5 16 groups</h2><p>Unknown selectors remain raw until a controlled display comparison proves their meaning.</p><table><tr><th>Identity</th><th>Destination</th><th>Selector</th><th>Data</th><th>Semantic</th><th>Packets / changes</th></tr>";
  for (uint8_t i = 0; i < b516GroupCount; ++i) {
    const B516Group& group = b516Groups[i];
    out += "<tr><td>" + hexBytes(group.identity, 4) + "</td><td>0x" + hexBytes(&group.destination, 1) + "</td><td>0x" + hexBytes(&group.selector, 1) + "</td>";
    out += "<td><code>" + hexBytes(group.data, group.dataLength) + "</code></td><td>" + String(b516Semantic(group.selector)) + "</td>";
    out += "<td>" + String(group.count) + " / " + String(group.changeCount) + "</td></tr>";
  }
  out += "</table></section>";
  out += livePageFooter(); server.sendContent(out); server.chunkedResponseFinalize();
}

void handleSetup() {
  if (!server.chunkedResponseModeStart(200,"text/html")) { server.send(505); return; }
  String out = pageHeader("Setup");
  out += "<section class='card'><h2>Wi-Fi onboarding and local integration</h2><form method='post' action='/save'>";
  out += "<label>Device name</label><input name='deviceName' value='" + htmlEscape(config.deviceName) + "'>";
  flushHtml(out);
  out += "<label>Available Wi-Fi networks</label><button type='button' onclick='scanWifi()'>Scan Wi-Fi</button><span id='scanStatus' class='muted'></span><select id='networks' onchange='selectWifi()'><option value=''>Select a scanned network...</option></select>";
  out += "<label>Wi-Fi SSID</label><input id='wifiSsid' name='wifiSsid' value='" + htmlEscape(config.wifiSsid) + "' placeholder='Select above or enter manually'>";
  out += "<label>Wi-Fi password</label><input type='password' name='wifiPassword' placeholder='Leave blank to keep current'>";
  out += "<div id='rf-filter'><h3>Display RF filter</h3><p>" + filterStatus() + "</p></div>";
  out += "<label><input style='width:auto' type='checkbox' name='identityFilterEnabled' " + String(config.identityFilterEnabled ? "checked" : "") + "> Enable 4-byte RF identity filter</label>";
  out += "<label>RF identity (8 hex digits)</label><input name='identity' value='" + (config.identityFilterEnabled ? hexBytes(config.identity, 4) : displaySuggestion()) + "' placeholder='Enter display identity'>";
  out += "<p>Enabling the filter selects packets to and from this display. Separate weather broadcasts may be excluded.</p>";
  flushHtml(out);
  out += "<label><input style='width:auto' type='checkbox' name='mqttEnabled' " + String(config.mqttEnabled ? "checked" : "") + "> Enable MQTT (read-only state topics)</label>";
  out += "<label>MQTT host</label><input name='mqttHost' value='" + htmlEscape(config.mqttHost) + "'><label>MQTT port</label><input name='mqttPort' value='" + String(config.mqttPort) + "'>";
  out += "<label>MQTT username</label><input name='mqttUsername' value='" + htmlEscape(config.mqttUsername) + "'><label>MQTT password</label><input type='password' name='mqttPassword' placeholder='Leave blank to keep current'>";
  out += "<label>MQTT base topic</label><input name='mqttBaseTopic' value='" + htmlEscape(config.mqttBaseTopic) + "'>";
  out += "<button>Save and reboot</button></form></section>";
  flushHtml(out);
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += "<section class='card'><h2>RF frequency calibration</h2><p>Local CC1101 FREQOFF correction for this physical module. The public default is 0; enter a value only after measuring against a reference receiver. It shifts the shared synthesizer and therefore tunes both RX and TX.</p><form method='post' action='/rf-calibration'><label>Signed FREQOFF steps (-120 to +120)</label><input required type='number' min='-120' max='120' name='txFrequencyOffsetSteps' value='" + String(config.txFrequencyOffsetSteps) + "'><p>One step is approximately 1.587 kHz. Existing version-1 values are migrated automatically.</p><button>Save RF calibration and reboot</button></form></section>";
  out += "<section id='active-requests' class='card'><h2>Active RF requests</h2>";
  if (activeSessionAuthorized()) out += "<p class='pill ok'>Unlocked in this browser for up to 30 minutes.</p>";
  else out += "<p>Unlock once to use Get values without entering a password on the Values page. The session is local to this browser and expires after 30 minutes.</p><form method='post' action='/active-unlock'><label>Active-read password</label><input required type='password' name='password' autocomplete='current-password'><button>Unlock Get values</button></form>";
  out += "</section>";
#endif
  flushHtml(out);
  out += "<section class='card'><h2>Local access passwords</h2><p>Stored only on this device. Leave a field blank to keep its current value.</p><form method='post' action='/credentials'><label>OTA / firmware-update password</label><input type='password' name='otaPassword' placeholder='Set or change password'>";
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += "<label>Active-read password</label><input type='password' name='activeReadPassword' placeholder='Set or change password'>";
#endif
  out += "<button>Save passwords and reboot</button></form></section>";
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += "<section class='card'><h2>Run five controlled reads</h2><p>Queries only the fixed register set. No arbitrary RF payload, address or write command is accepted. The radio must first verify RX state.</p><form method='post' action='/active-read'><label>Active-read password</label><input required type='password' name='password'><button>Run five read probes</button></form></section>";
#endif
  flushHtml(out);
  out += F("<script>async function scanWifi(){const s=document.getElementById('scanStatus'),q=document.getElementById('networks');s.textContent=' Scanning...';q.innerHTML='<option value=\"\">Scanning...</option>';try{const r=await fetch('/wifiscan.json',{cache:'no-store'}),d=await r.json();if(r.status===202||d.status==='scanning'){setTimeout(scanWifi,750);return;}q.innerHTML='<option value=\"\">Select a scanned network...</option>';for(const n of d.networks){const o=document.createElement('option');o.value=n.ssid;o.textContent=n.ssid+' ('+n.rssi+' dBm, '+(n.secure?'secured':'open')+')';q.appendChild(o)}s.textContent=' '+d.networks.length+' network(s) found';}catch(e){s.textContent=' Scan failed';}}function selectWifi(){const q=document.getElementById('networks');if(q.value)document.getElementById('wifiSsid').value=q.value;}</script>");
  out += pageFooter();
  flushHtml(out); server.chunkedResponseFinalize();
}

void handleWifiScanJson() {
  int count = WiFi.scanComplete();
  if (!wifiScanStarted || count == WIFI_SCAN_FAILED) {
    WiFi.scanDelete();
    WiFi.scanNetworks(true, true);
    wifiScanStarted = true;
    server.send(202, "application/json", "{\"status\":\"scanning\"}");
    return;
  }
  if (count == WIFI_SCAN_RUNNING) {
    server.send(202, "application/json", "{\"status\":\"scanning\"}");
    return;
  }
  String out = "{\"networks\":[";
  out.reserve(256 + max(count, 0) * 96);
  bool first = true;
  for (int i = 0; i < count; ++i) {
    const String ssid = WiFi.SSID(i);
    if (!ssid.length()) continue;
    if (!first) out += ',';
    first = false;
    out += "{\"ssid\":\"" + jsonEscape(ssid) + "\",\"rssi\":" + String(WiFi.RSSI(i));
    out += ",\"secure\":" + String(WiFi.encryptionType(i) == ENC_TYPE_NONE ? "false" : "true") + "}";
  }
  out += "]}";
  WiFi.scanDelete();
  wifiScanStarted = false;
  server.send(200, "application/json", out);
}

void copyArgument(const char* name, char* target, size_t size) {
  if (!server.hasArg(name)) return;
  const String value = server.arg(name); strncpy(target, value.c_str(), size - 1); target[size - 1] = 0;
}

bool validDevicePassword(const String& value) {
  if (value.length() < 8 || value.length() > 32) return false;
  for (size_t i = 0; i < value.length(); ++i)
    if (static_cast<uint8_t>(value[i]) < 0x20 || static_cast<uint8_t>(value[i]) > 0x7e) return false;
  return true;
}

void handleSave() {
  const bool enableFilter = server.hasArg("identityFilterEnabled");
  uint8_t identity[4] = {};
  if (enableFilter && !parseIdentity(server.arg("identity"), identity)) {
    server.send(400, "text/plain", "Identity must contain exactly 8 hexadecimal digits."); return;
  }
  copyArgument("deviceName", config.deviceName, sizeof(config.deviceName));
  copyArgument("wifiSsid", config.wifiSsid, sizeof(config.wifiSsid));
  if (server.arg("wifiPassword").length()) copyArgument("wifiPassword", config.wifiPassword, sizeof(config.wifiPassword));
  config.identityFilterEnabled = enableFilter;
  if (config.identityFilterEnabled) memcpy(config.identity, identity, 4); else memset(config.identity, 0, 4);
  config.mqttEnabled = server.hasArg("mqttEnabled");
  copyArgument("mqttHost", config.mqttHost, sizeof(config.mqttHost));
  copyArgument("mqttUsername", config.mqttUsername, sizeof(config.mqttUsername));
  if (server.arg("mqttPassword").length()) copyArgument("mqttPassword", config.mqttPassword, sizeof(config.mqttPassword));
  copyArgument("mqttBaseTopic", config.mqttBaseTopic, sizeof(config.mqttBaseTopic));
  config.mqttPort = constrain(server.arg("mqttPort").toInt(), 1, 65535);
  saveConfig(); server.send(200, "text/html", "<p>Saved. Rebooting...</p>"); delay(500); ESP.restart();
}

void handleCredentials() {
  const String newOtaPassword = server.arg("otaPassword");
  if (newOtaPassword.length() && !validDevicePassword(newOtaPassword)) {
    server.send(400, "text/plain", "OTA password must use 8-32 printable ASCII characters."); return;
  }
#if defined(CALORBRIDGE_ACTIVE_READS)
  const String activeReadPassword = server.arg("activeReadPassword");
  if (activeReadPassword.length() && !validDevicePassword(activeReadPassword)) {
    server.send(400, "text/plain", "Active-read password must use 8-32 printable ASCII characters."); return;
  }
  if (activeReadPassword.length()) copyArgument("activeReadPassword", config.activeReadPassword, sizeof(config.activeReadPassword));
#endif
  if (!newOtaPassword.length()
#if defined(CALORBRIDGE_ACTIVE_READS)
      && !server.arg("activeReadPassword").length()
#endif
  ) {
    server.send(400, "text/plain", "Provide at least one password to change."); return;
  }
  if (newOtaPassword.length()) copyArgument("otaPassword", config.otaPassword, sizeof(config.otaPassword));
  saveConfig(); server.send(200, "text/html", "<p>Passwords saved. Rebooting...</p>"); delay(500); ESP.restart();
}

void handleRfCalibration() {
  if (!server.hasArg("txFrequencyOffsetSteps")) {
    server.send(400, "text/plain", "Missing frequency offset."); return;
  }
  const long requested = server.arg("txFrequencyOffsetSteps").toInt();
  if (requested < -120 || requested > 120) {
    server.send(400, "text/plain", "Frequency offset must be between -120 and +120 steps."); return;
  }
  config.txCalibrationVersion = 2;
  config.txFrequencyOffsetSteps = static_cast<int8_t>(requested);
  saveConfig();
  server.send(200, "text/html", "<p>RF calibration saved. Rebooting...</p>");
  delay(500);
  ESP.restart();
}

#if defined(CALORBRIDGE_ACTIVE_READS)
void handleActiveUnlock() {
  if (!config.activeReadPassword[0] || !server.hasArg("password") ||
      server.arg("password") != config.activeReadPassword) {
    server.send(403, "text/plain", "Active-read password rejected.");
    return;
  }
  activeSessionToken = newActiveSessionToken();
  activeSessionExpires = millis() + kActiveSessionDurationMs;
  server.sendHeader("Set-Cookie", String(kActiveSessionCookie) + "=" + activeSessionToken +
                    "; Max-Age=1800; Path=/; SameSite=Strict; HttpOnly");
  server.sendHeader("Location", "/values", true);
  server.send(303, "text/plain", "");
}

void handleActiveRead() {
  if (!activeReadAuthorized()) {
    server.send(403, "text/plain", "Active-read password rejected.");
    return;
  }
  if (!startReadProbeRun()) {
    server.send(409, "text/plain", "Read probes were not started; see serial diagnostics.");
    return;
  }
  server.send(202, "text/html", "<p>Five read probes started. View diagnostics or serial output for matched replies.</p>");
}

void handleB513Probe() {
  if (!activeReadAuthorized()) {
    server.sendHeader("Location", "/setup#active-requests", true);
    server.send(303, "text/plain", "");
    return;
  }
  if (!startB513ProbeRun()) {
    server.send(409, "text/plain", "Observed B5 13/04 probe was not started.");
    return;
  }
  server.sendHeader("Location", "/values?get_values=started", true);
  server.send(303, "text/plain", "");
}
#endif

void sendStateJson(bool fibaroOnly, bool integrationSnapshot = false) {
  if (!server.chunkedResponseModeStart(200,"application/json")) { server.send(505); return; }
  String out = "{\"schema_version\":1,\"firmware_version\":\"" + String(kFirmwareVersion) + "\",\"mode\":\"" + String(kFirmwareMode) + "\"";
  if (integrationSnapshot) {
    out += ",\"revision\":" + String(stateRevision);
    out += ",\"last_update_age_s\":";
    out += lastStateUpdateMillis ? String((millis() - lastStateUpdateMillis) / 1000) : "null";
  }
  out += ",\"fields\":{";
  bool first = true;
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
    const auto& field = calorbridge::kFieldDefinitions[i];
    if (field.flags & calorbridge::kSensitive) continue;
    if (fibaroOnly && !(field.flags & calorbridge::kMqttDefault)) continue;
    if (!first) out += ',';
    first = false;
    out += "\"" + String(field.key) + "\":" + stateContractJson(i);
    if(out.length()>900) {server.sendContent(out); out=""; serviceRadio();}
  }
  out += "}}"; server.sendContent(out); server.chunkedResponseFinalize();
}

// A browser, Home Assistant helper, Fibaro or any other local client first
// reads the complete snapshot. It then repeats the request with ?since=N.
// Returning 204 when no RF-derived field update has arrived avoids delivering
// stale snapshots and needs no persistent socket on the constrained ESP8266.
void sendIntegrationJson() {
  server.sendHeader("Cache-Control", "no-store");
  if (server.hasArg("since") && server.arg("since") == String(stateRevision)) {
    server.sendHeader("X-CalorBridge-Revision", String(stateRevision));
    server.send(204, "application/json", "");
    return;
  }
  server.sendHeader("X-CalorBridge-Revision", String(stateRevision));
  sendStateJson(false, true);
}

void sendFieldsJson() {
  if (!server.chunkedResponseModeStart(200,"application/json")) { server.send(505); return; }
  String out = "{\"schema_version\":1,\"mode\":\"" + String(kFirmwareMode) + "\",\"fields\":[";
  bool first = true;
  for (size_t i = 0; i < calorbridge::kFieldDefinitionCount; ++i) {
    const auto& f = calorbridge::kFieldDefinitions[i];
    if (f.flags & calorbridge::kSensitive) continue;
    if (!first) out += ',';
    first = false;
    out += "{\"key\":\"" + String(f.key) + "\",\"model\":" + (f.model ? "\"" + String(f.model) + "\"" : "null");
    out += ",\"register\":" + String(f.register_address) + ",\"offset\":" + String(f.offset) + ",\"state\":" + stateContractJson(i) + "}";
    if(out.length()>900) {server.sendContent(out); out=""; serviceRadio();}
  }
  out += "]}"; server.sendContent(out); server.chunkedResponseFinalize();
}

void sendDiagnostics() {
  String out = "{\"firmware_version\":\"" + String(kFirmwareVersion) + "\",\"verified_baseline\":\"" + String(kVerifiedBaselineVersion) + "\",\"mode\":\"" + String(kFirmwareMode) + "\",\"radio_present\":" + String(radioStats.present ? "true" : "false");
  out += ",\"cc1101_partnum\":" + String(radioStats.partnum) + ",\"cc1101_version\":" + String(radioStats.version);
  out += ",\"pa_table\":" + String(kCcPaTable) + ",\"pa_table_readback\":" + String(radioStats.paTableReadback) + ",\"tx_power_dbm\":" + String(kCcTxPowerDbm);
  out += ",\"rf_frequency_offset_steps\":" + String(config.txFrequencyOffsetSteps) + ",\"rf_frequency_offset_khz\":" + String(config.txFrequencyOffsetSteps * 1.586914, 2) + ",\"rf_frequency_offset_register\":" + String(ccFrequencyOffsetRegister()) + ",\"rf_base_frequency_register_low\":81";
  out += ",\"marcstate\":" + String(radioStats.marcState) + ",\"rssi_dbm\":" + String(radioStats.rssiDbm);
  out += ",\"packet_signal\":{\"packet_count\":" + String(packetSignal.count) +
         ",\"samples\":" + String(packetSignal.samples) + ",\"average_dbm\":" +
         (packetSignal.samples ? String(packetSignal.averageDbm()) : String("null")) + "}";
  out += ",\"identity_filter\":{\"enabled\":" + String(config.identityFilterEnabled ? "true" : "false") +
         ",\"accepted\":" + String(radioStats.filterAccepted) +
         ",\"rejected\":" + String(radioStats.filtered) + "}";
  out += ",\"active_read_build\":" + String(kActiveReadBuild ? "true" : "false");
  out += ",\"experimental_tx\":{\"completed\":" + String(experimentalTx.completed) +
         ",\"validation_rejected\":" + String(experimentalTx.validationRejected) +
         ",\"transport_rejected\":" + String(experimentalTx.transportRejected) +
         ",\"fifo_drained\":" + String(experimentalTx.fifoDrained) +
         ",\"fifo_underflow\":" + String(experimentalTx.fifoUnderflow) +
         ",\"last_fifo_loaded\":" + String(experimentalTx.lastFifoLoaded) +
         ",\"last_fifo_remaining\":" + String(experimentalTx.lastFifoRemaining) +
         ",\"last_end_state\":" + String(experimentalTx.lastEndState) + "}";
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += ",\"read5\":{\"active\":" + String(readProbeRun.active ? "true" : "false") +
         ",\"sent\":" + String(readProbeRun.sent) + ",\"rf_replies\":" +
         String(readProbeRun.replies) + ",\"no_rf_reply\":" + String(readProbeRun.noRfReply) +
         ",\"transport_failures\":" + String(readProbeRun.transportFailures) + "}";
  out += ",\"b513_probe\":{\"active\":" + String(b513ProbeRun.active ? "true" : "false") +
         ",\"sent\":" + String(b513ProbeRun.sent) +
         ",\"transport_failures\":" + String(b513ProbeRun.transportFailures) +
         ",\"accepted_during_window\":" + String(b513ProbeRun.acceptedDuringWindow) + "}";
  out += ",\"active_read_password_configured\":" + String(config.activeReadPassword[0] ? "true" : "false");
#endif
  out += ",\"peak_rssi_dbm\":" + String(radioStats.peakRssiDbm) + ",\"rssi_samples\":" + String(radioStats.rssiSamples);
  out += ",\"packet_interrupts\":" + String(radioStats.packetInterrupts);
  out += ",\"frequency_estimate\":" + String(radioStats.frequencyEstimate);
  out += ",\"packet_status\":" + String(radioStats.packetStatus) + ",\"rx_bytes\":" + String(radioStats.rxBytes);
  out += ",\"crc_valid\":" + String(radioStats.crcValid) + ",\"crc_rejected\":" + String(radioStats.crcRejected);
  out += ",\"fifo_overflow\":" + String(radioStats.fifoOverflow) + ",\"queue_overflow\":" + String(radioStats.queueOverflow);
  out += ",\"queue_depth\":" + String(packetQueueCount) + ",\"spi_timeouts\":" + String(radioStats.spiTimeouts);
  out += ",\"radio_recoveries\":" + String(radioStats.recoveries) + ",\"blocked_strobes\":" + String(radioStats.blockedStrobes);
  out += ",\"packet_history_count\":" + String(packetHistoryCount) + ",\"packet_history_total\":" + String(packetHistoryTotal);
  out += ",\"packet_family_count\":" + String(packetFamilyCount);
  out += ",\"wifi_status\":" + String(static_cast<int>(WiFi.status()));
  out += ",\"wifi_connected\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false");
  out += ",\"setup_ap\":" + String(setupApMode ? "true" : "false");
  out += ",\"ip_address\":\"" + String(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "") + "\"";
  out += ",\"filtered\":" + String(radioStats.filtered) + ",\"identity_filter_enabled\":" + String(config.identityFilterEnabled ? "true" : "false");
  out += ",\"ota_enabled\":" + String(otaStarted ? "true" : "false") +
         ",\"free_sketch_bytes\":" + String(ESP.getFreeSketchSpace()) +
         ",\"flash_bytes\":" + String(ESP.getFlashChipRealSize()) +
         ",\"free_heap_bytes\":" + String(ESP.getFreeHeap()) +
         ",\"max_free_block_bytes\":" + String(ESP.getMaxFreeBlockSize()) +
         ",\"heap_fragmentation_pct\":" + String(ESP.getHeapFragmentation()) +
         ",\"uptime_ms\":" + String(millis());
  out += ",\"observed_identities\":[";
  for (uint8_t i = 0; i < observedIdentityCount; ++i) { if (i) out += ','; out += "{\"id\":\"" + hexBytes(observedIdentities[i], 4) + "\",\"count\":" + String(observedCounts[i]) + "}"; }
  out += "]}"; server.send(200, "application/json", out);
}

void sendPacketHistory() {
  if (!server.chunkedResponseModeStart(200, "application/json")) { server.send(505); return; }
  String out = "{\"firmware_version\":\"" + String(kFirmwareVersion) + "\",\"mode\":\"" + String(kFirmwareMode) + "\",\"total\":" + String(packetHistoryTotal) + ",\"retained\":" + String(packetHistoryCount) + ",\"packets\":[";
  for (uint8_t i = 0; i < packetHistoryCount; ++i) {
    if (i) out += ',';
    const uint8_t index = (packetHistoryHead + kPacketHistoryDepth - packetHistoryCount + i) % kPacketHistoryDepth;
    const RadioPacket& packet = packetHistory[index];
    out += "{\"received_ms\":" + String(packet.receivedMillis);
    out += ",\"rssi_dbm\":" + String(rssiToDbm(packet.rawRssi));
    out += ",\"lqi\":" + String(packet.lqi) + ",\"frequency_estimate\":" + String(packet.frequencyEstimate);
    out += ",\"raw_hex\":\"" + packetHistoryHex(packet) + "\"}";
    if (out.length() > 900) { server.sendContent(out); out = ""; serviceRadio(); }
  }
  out += "]}";
  server.sendContent(out);
  server.chunkedResponseFinalize();
}

void sendPacketFamilies() {
  String out = "{\"firmware_version\":\"" + String(kFirmwareVersion) + "\",\"mode\":\"read_only\",\"families\":[";
  out.reserve(10000);
  for (uint8_t i = 0; i < packetFamilyCount; ++i) {
    if (i) out += ',';
    const PacketFamily& family = packetFamilies[i];
    out += "{\"count\":" + String(family.count) + ",\"first_ms\":" + String(family.firstMillis);
    out += ",\"last_ms\":" + String(family.lastMillis) + ",\"key_hex\":\"" + hexBytes(family.key, family.keyLength) + "\"";
    out += ",\"last_raw_hex\":\"" + hexBytes(family.last.data, family.last.length) + "\"}";
  }
  out += "]}";
  server.send(200, "application/json", out);
}

void sendB516Groups() {
  String out = "{\"firmware_version\":\"" + String(kFirmwareVersion) + "\",\"mode\":\"" + String(kFirmwareMode) + "\",\"groups\":[";
  out.reserve(9000);
  for (uint8_t i = 0; i < b516GroupCount; ++i) {
    if (i) out += ',';
    const B516Group& group = b516Groups[i];
    out += "{\"identity\":\"" + hexBytes(group.identity, 4) + "\",\"destination\":\"" + hexBytes(&group.destination, 1) + "\"";
    out += ",\"selector\":\"" + hexBytes(&group.selector, 1) + "\",\"semantic\":\"" + String(b516Semantic(group.selector)) + "\"";
    out += ",\"declared_count\":" + String(group.declaredCount) + ",\"data_hex\":\"" + hexBytes(group.data, group.dataLength) + "\"";
    out += ",\"count\":" + String(group.count) + ",\"change_count\":" + String(group.changeCount);
    out += ",\"first_ms\":" + String(group.firstMillis) + ",\"last_ms\":" + String(group.lastMillis) + ",\"changed_offsets\":[";
    bool first = true;
    for (uint8_t offset = 0; offset < group.dataLength; ++offset) {
      if (!group.changed[offset]) continue;
      if (!first) out += ',';
      out += String(offset);
      first = false;
    }
    out += "]}";
  }
  out += "]}";
  server.send(200, "application/json", out);
}

void handleHardware() {
  String out = pageHeader("Hardware");
  if (otaStarted) out += F("<p><a href='/firmware'>Update firmware over Wi-Fi</a></p>");
  out += "<section class='card'><h2>RF bridge</h2><p>Firmware: " + String(kFirmwareVersion) + " (live-validated baseline " + String(kVerifiedBaselineVersion) + ")</p><p>Board: ESP8266 D1 mini-compatible</p><p>CC1101: PARTNUM 0x" + String(radioStats.partnum, HEX) + ", VERSION 0x" + String(radioStats.version, HEX) + "</p><p>868.290 MHz, 38.593 kbaud, 2-GFSK, sync D3 91 D3 91</p>";
#if defined(CALORBRIDGE_ACTIVE_READS)
  out += "<p><b>Active-read mode:</b> only five fixed queries, password-protected in Setup, serial/web triggered and RX-state checked. TX power: 0 dBm (PATABLE 0x50).</p>";
#else
  out += "<p><b>RX-only enforcement:</b> allow-listed strobes only; no STX implementation; PATABLE=00.</p>";
#endif
  out += "<h3>Wiring</h3><code>CS D8 · MOSI D7 · MISO D6 · SCK D5 · GDO0 D2 · GDO2 NC</code><h3>Last packet</h3><code>" + htmlEscape(radioStats.lastRaw) + "</code></section>" + pageFooter();
  server.send(200, "text/html", out);
}

bool firmwareAuthorized() {
  return otaStarted && !setupApMode && otaPassword.length() >= 8 && otaPassword.length() <= 32 &&
         server.authenticate("admin", otaPassword.c_str());
}

void handleFirmwareUpload() {
  HTTPUpload& upload = server.upload();
  switch (upload.status) {
    case UPLOAD_FILE_START:
      if (webUploadActive && Update.isRunning()) Update.end(false);
      webUploadComplete = false;
      webUploadActive = firmwareAuthorized() && upload.name == "firmware" &&
                        Update.begin(ESP.getFreeSketchSpace(), U_FLASH);
      if (webUploadActive && server.hasArg("md5") && !Update.setMD5(server.arg("md5").c_str())) {
        Update.end(false);
        webUploadActive = false;
      }
      break;
    case UPLOAD_FILE_WRITE:
      if (webUploadActive && Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        Update.end(false);
        webUploadActive = false;
      }
      break;
    case UPLOAD_FILE_END:
      webUploadComplete = webUploadActive && upload.totalSize > 0;
      break;
    case UPLOAD_FILE_ABORTED:
      if (webUploadActive) Update.end(false);
      webUploadActive = webUploadComplete = false;
      break;
  }
}

void beginWeb() {
#if defined(CALORBRIDGE_ACTIVE_READS)
  server.collectHeaders("Cookie");
#endif
  server.on("/firmware", HTTP_GET, []() {
    if (!firmwareAuthorized()) return server.requestAuthentication(DIGEST_AUTH);
    server.send(200, "text/html", pageHeader("Firmware update") +
      F("<section class='card'><h2>Firmware update</h2><p>Available update space: ") +
      String(ESP.getFreeSketchSpace() / 1024) + F(" KiB</p><form method='post' enctype='multipart/form-data'>"
        "<label>CalorBridge firmware (.bin)</label><input required name='firmware' type='file' accept='.bin'>"
        "<button>Install and restart</button></form></section>") + pageFooter());
  });
  server.on("/firmware", HTTP_POST, []() {
    if (!firmwareAuthorized()) return server.requestAuthentication(DIGEST_AUTH);
    const bool success = webUploadActive && webUploadComplete && Update.end(true);
    if (webUploadActive && Update.isRunning()) Update.end(false);
    webUploadActive = webUploadComplete = false;
    if (!success) return server.send(400, "text/plain", "Firmware upload failed");
    server.send(200, "text/plain", "Firmware installed. Restarting.");
    delay(200);
    ESP.restart();
  }, handleFirmwareUpload);
  server.on("/", handleRoot); server.on("/values", handleValues); server.on("/setup", handleSetup);
  server.on("/save", HTTP_POST, handleSave); server.on("/hardware", handleHardware);
  server.on("/credentials", HTTP_POST, handleCredentials);
#if defined(CALORBRIDGE_ACTIVE_READS)
  server.on("/rf-calibration", HTTP_POST, handleRfCalibration);
  server.on("/active-unlock", HTTP_POST, handleActiveUnlock);
  server.on("/active-read", HTTP_POST, handleActiveRead);
  server.on("/active-b513", HTTP_POST, handleB513Probe);
#endif
  server.on("/wifiscan.json", handleWifiScanJson);
  server.on("/api/v1/state", [](){ sendStateJson(false); });
  server.on("/api/v1/integration", HTTP_GET, sendIntegrationJson);
  server.on("/api/v1/fields", sendFieldsJson); server.on("/data.json", [](){ sendStateJson(true); });
  server.on("/api/v1/rf-count", HTTP_GET, [](){ server.send(200, "text/plain", String(packetSignal.count)); });
  server.on("/diagnostics.json", sendDiagnostics);
  server.on("/api/v1/rf-packets", sendPacketHistory);
  server.on("/api/v1/rf-families", sendPacketFamilies);
  server.on("/api/v1/b516", sendB516Groups);
  server.onNotFound([](){ if (setupApMode) server.sendHeader("Location", "http://192.168.4.1/setup", true); server.send(setupApMode ? 302 : 404, "text/plain", setupApMode ? "" : "Not found"); });
  server.begin();
}

void startSetupAp() {
  if (setupApMode) return;
  setupApMode = true;
  WiFi.mode(WIFI_AP_STA);
  String apName = String(config.deviceName) + "-setup";
  if (apName.length() > 31) apName.remove(31);
  WiFi.softAP(apName.c_str());
  dnsServer.start(53, "*", WiFi.softAPIP());
}

void beginWifi() {
  WiFi.persistent(false);
  WiFi.hostname(config.deviceName);
  if (config.wifiSsid[0]) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(config.wifiSsid, config.wifiPassword);
    wifiConnectStarted = millis();
    lastWifiReconnectAttempt = millis();
  } else {
    startSetupAp();
  }
}

void maintainWifi() {
  const wl_status_t status = WiFi.status();
  if (status != lastReportedWifiStatus) {
    Serial.printf("Wi-Fi status: %d, setup AP: %s, IP: %s\n",
                  static_cast<int>(status), setupApMode ? "yes" : "no",
                  status == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-");
    lastReportedWifiStatus = status;
  }

  if (status == WL_CONNECTED) {
    wifiConnectStarted = 0;
    if (setupApMode) {
      dnsServer.stop();
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      setupApMode = false;
    }
    if (!mdnsStarted && MDNS.begin(config.deviceName)) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted = true;
    }
    return;
  }

  if (!config.wifiSsid[0]) {
    startSetupAp();
    return;
  }
  if (!wifiConnectStarted) wifiConnectStarted = millis();
  if (millis() - wifiConnectStarted >= kWifiConnectTimeoutMs) startSetupAp();

  if (millis() - lastWifiReconnectAttempt >= kWifiReconnectIntervalMs) {
    lastWifiReconnectAttempt = millis();
    // Keep the setup AP available while retrying the saved station network.
    if (setupApMode) WiFi.mode(WIFI_AP_STA);
    WiFi.begin(config.wifiSsid, config.wifiPassword);
    Serial.println("Wi-Fi: retrying saved network");
  }
}

void maintainMqtt() {
  if (!config.mqttEnabled || !config.mqttHost[0] || WiFi.status() != WL_CONNECTED) return;
  if (mqttClient.connected()) { mqttClient.loop(); return; }
  if (millis() - lastMqttAttempt < 10000) return;
  // A PubSubClient connect is synchronous. Only attempt it during an RF-idle
  // window and use a bounded socket timeout; FIFO service always has priority.
  if (packetQueueCount || digitalRead(kGdo0) == HIGH ||
      (radioStats.lastPacketMillis && millis() - radioStats.lastPacketMillis < 250)) return;
  lastMqttAttempt = millis(); mqttClient.setServer(config.mqttHost, config.mqttPort);
  const String availability = topicRoot() + "/status";
  bool connected = mqttClient.connect(config.deviceName, config.mqttUsername, config.mqttPassword, availability.c_str(), 0, true, "offline");
  if (connected) mqttClient.publish(availability.c_str(), "online", true);
}

void radioHealth() {
  if (millis() - lastRadioHealth < 10000) return;
  lastRadioHealth = millis();
  uint8_t value = 0;
  if (ccRead(kCcMarcState, value, true)) radioStats.marcState = value & 0x1F;
  if (ccRead(kCcFreqEst, value, true)) radioStats.frequencyEstimate = static_cast<int8_t>(value);
  if (ccRead(kCcPktStatus, value, true)) radioStats.packetStatus = value;
  if (ccRead(kCcRxBytes, value, true)) radioStats.rxBytes = value;
  if (ccRead(kCcRssi, value, true)) radioStats.rssiDbm = rssiToDbm(value);
  noInterrupts(); radioStats.packetInterrupts = packetIrqTotal; interrupts();
  if (radioStats.marcState == 0x13 || radioStats.marcState == 0x14 || radioStats.marcState == 0x15) {
    Serial.println(F("{\"message_type\":\"safety_alarm\",\"event\":\"unexpected_tx_state\"}"));
    ccInitialize();
  } else if (radioStats.marcState != 0x0D) ccRecoverRx(F("unexpected_marcstate"));
  Serial.printf("{\"message_type\":\"diagnostics\",\"firmware_version\":\"%s\",\"mode\":\"%s\",\"radio_present\":%s,\"cc1101_version\":%u,\"marcstate\":%u,\"rssi_dbm\":%d,\"peak_rssi_dbm\":%d,\"packet_interrupts\":%lu,\"frequency_estimate\":%d,\"packet_status\":%u,\"rx_bytes\":%u,\"crc_valid\":%lu,\"crc_rejected\":%lu,\"fifo_overflow\":%lu,\"queue_overflow\":%lu,\"spi_timeouts\":%lu,\"identity_mode\":\"%s\"}\n",
                kFirmwareVersion, kFirmwareMode, radioStats.present ? "true" : "false", radioStats.version,
                radioStats.marcState, radioStats.rssiDbm, radioStats.peakRssiDbm,
                static_cast<unsigned long>(radioStats.packetInterrupts), radioStats.frequencyEstimate,
                radioStats.packetStatus, radioStats.rxBytes,
                static_cast<unsigned long>(radioStats.crcValid),
                static_cast<unsigned long>(radioStats.crcRejected),
                static_cast<unsigned long>(radioStats.fifoOverflow),
                static_cast<unsigned long>(radioStats.queueOverflow),
                static_cast<unsigned long>(radioStats.spiTimeouts),
                config.identityFilterEnabled ? "filtered" : "observe");
}

}  // namespace

void setup() {
  pinMode(kLed, OUTPUT); digitalWrite(kLed, HIGH); pinMode(kCsn, OUTPUT); pinMode(kGdo0, INPUT); ccDeselect();
  Serial.begin(115200); delay(100); Serial.println();
  Serial.printf("CalorBridge 470f %s v%s boot (baseline v%s)\n", kFirmwareMode,
                kFirmwareVersion, kVerifiedBaselineVersion);
  loadConfig(); SPI.begin(); ccInitialize();
  attachInterrupt(digitalPinToInterrupt(kGdo0), onPacketReady, RISING);
  wifiClient.setTimeout(1000);
  mqttClient.setSocketTimeout(1);
  mqttClient.setKeepAlive(30);
  beginWifi(); beginWeb();
  Serial.printf("Web: http://%s/  RF: %s  identity mode: %s\n", setupApMode ? "192.168.4.1" : WiFi.localIP().toString().c_str(), radioStats.present ? "CC1101 detected" : "CC1101 missing", config.identityFilterEnabled ? "filtered" : "observe");
}

void loop() {
  serviceRadio();
  processQueuedPacket();
  serviceRadio();
  sampleRssi();
  maintainWifi();
  serviceOta();
  serviceSerialConsole();
  serviceReadProbeRun();
#if defined(CALORBRIDGE_ACTIVE_READS)
  serviceB513ProbeRun();
#endif
  if (setupApMode) dnsServer.processNextRequest();
  if (mdnsStarted) MDNS.update();
  server.handleClient();
  serviceRadio();
  serviceStatePublishing();
  serviceRadio();
  maintainMqtt();
  serviceRadio();
  radioHealth();
  yield();
}

