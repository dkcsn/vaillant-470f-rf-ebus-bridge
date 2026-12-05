#pragma once
#include <stdint.h>

namespace calorbridge {
// Call with the RSSI status byte's decoded value from a CRC-valid Vaillant frame.
struct PacketSignal {
  static constexpr uint8_t window = 8;
  uint32_t count = 0;
  uint8_t samples = 0;

  void record(int16_t dbm) {
    sum += dbm - readings[next];
    readings[next] = dbm;
    next = (next + 1) % window;
    if (samples < window) ++samples;
    ++count;
  }

  int averageDbm() const {
    // Round to the nearest whole dBm. The UI represents an empty window separately.
    return samples ? (sum + (sum < 0 ? -samples / 2 : samples / 2)) / samples : 0;
  }

 private:
  int16_t readings[window] = {};
  int16_t sum = 0;
  uint8_t next = 0;
};
}
