#pragma once
#include <stdint.h>
#include <string.h>

namespace calorbridge {
// One outstanding lookup on the observed link. An intervening request
// supersedes it, and each validated reply consumes it exactly once.
struct RegisterLookup {
  uint8_t peer[4] = {}, reg = 0, offset = 0;
  bool pending = false;
  bool seenRequest = false;

  bool standalone(const uint8_t* id, uint8_t dst, const uint8_t* body,
                  uint8_t size, uint32_t now) const {
    // During a lookup, a conflicting or duplicate frame cannot use the fallback.
    return !(seenRequest && now - started <= 200) && id[3] == 0x15 &&
           dst != 0x15 && dst != 0x08 && dst != 0x26 && dst != 0xfe && dst != 0xff &&
           size >= 6 && body[0] == 9 && body[1] == 0x29 && size == 3 + body[2];
  }

  uint32_t started = 0;

  bool observe(const uint8_t* id, uint8_t dst, const uint8_t* body,
               uint8_t size, uint32_t now) {
    if (size < 3 || body[0] != 9 || body[1] != 0x29 || size != 3 + body[2]) return false;
    if (dst == 0x15 && id[3] != dst && size == 6 && body[3] == 0x29) {
      memcpy(peer, id, sizeof(peer));
      reg = body[4];
      offset = body[5];
      started = now;
      seenRequest = true;
      pending = true;
      return false;
    }
    if (!pending || now - started > 200 || id[3] != 0x15 ||
        dst != peer[3] || memcmp(id, peer, 3) != 0 ||
        size < 6 || body[3] != reg || body[4] != offset) return false;
    pending = false;
    return true;
  }
};
}
