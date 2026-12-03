#pragma once
#include <stdint.h>
#include <string.h>

namespace calorbridge {
inline bool displayEndpoint(uint8_t address) {
  return address != 0x08 && address != 0x15 && address != 0x26 &&
         address != 0xfe && address != 0xff && address != 0xaa;
}

// Infer the display endpoint only from recognized directed exchanges with 15.
// Packets supplied here have already passed the radio CRC check.
struct DisplayIdentity {
  uint8_t id[4] = {};
  bool seen = false;
  bool ambiguous = false;

  void observe(const uint8_t* src, uint8_t dst, const uint8_t* body, uint8_t size) {
    if (size < 4 || body[2] + 3 != size) return;
    bool fromDisplay = dst == 0x15 && displayEndpoint(src[3]);
    bool toDisplay = src[3] == 0x15 && displayEndpoint(dst);
    if (!fromDisplay && !toDisplay) return;
    bool lookup = body[0] == 9 && body[1] == 0x29 &&
        (fromDisplay ? size == 6 && body[3] == 0x29 : size >= 6);
    bool poll = body[0] == 0x16 && (body[1] == 8 || body[1] == 12) &&
        (fromDisplay ? size == 4 && body[3] == body[1] : body[2] == (body[1] == 8 ? 16 : 4));
    if (!lookup && !poll) return;
    uint8_t candidate[4] = {src[0], src[1], src[2], fromDisplay ? src[3] : dst};
    if (!seen) memcpy(id, candidate, sizeof(id));
    else if (memcmp(id, candidate, sizeof(id))) ambiguous = true;
    seen = true;
  }
};

inline bool identityMatches(const uint8_t* selected, const uint8_t* src, uint8_t dst) {
  return !memcmp(selected, src, 3) && (selected[3] == src[3] || selected[3] == dst);
}
}
