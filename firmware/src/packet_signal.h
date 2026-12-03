#pragma once
#include "display_identity.h"

namespace calorbridge {
// Call with the RSSI status byte's decoded value from a CRC-valid Vaillant frame.
struct PacketSignal {
  static constexpr uint8_t window = 8;
  uint32_t count = 0;
  uint8_t samples = 0;

  bool accept(bool filtered, const uint8_t* selected, const uint8_t* src,
              uint8_t dst, int16_t dbm) {
    if (filtered && !identityMatches(selected, src, dst)) return false;
    sum += dbm - readings[next];
    readings[next] = dbm;
    next = (next + 1) % window;
    if (samples < window) ++samples;
    ++count;
    return true;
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
