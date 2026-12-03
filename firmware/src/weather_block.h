#pragma once
#include <stdint.h>
#include <stdio.h>

namespace calorbridge {
struct PacketClock { char date[11]; char time[9]; };
inline bool clockByte(uint8_t b, unsigned limit, unsigned minimum = 0) {
  unsigned value = (b >> 4) * 10 + (b & 15);
  return (b & 15) <= 9 && (b >> 4) <= 9 && value >= minimum && value <= limit;
}

inline bool decodePacketClock(uint8_t dst, const uint8_t* d, unsigned count, PacketClock& c) {
  const bool weather = dst == 0x16 && count == 12 && d[0] == 2;
  const bool clock = (dst == 0x15 || dst == 0xfe) && count == 8 && d[0] == 0;
  if (!weather && !clock) return false;
  const uint8_t* p = d + (weather ? 2 : 1);
  if (!clockByte(p[0],59) || !clockByte(p[1],59) || !clockByte(p[2],23) ||
      !clockByte(p[3],31,1) || !clockByte(p[4],12,1) || !clockByte(p[6],99)) return false;
  snprintf(c.date,sizeof(c.date),"20%02x-%02x-%02x",p[6],p[4],p[3]);
  snprintf(c.time,sizeof(c.time),"%02x:%02x:%02x",p[2],p[1],p[0]);
  return true;
}

inline bool replyShape(uint8_t source, uint8_t destination, uint8_t selector, unsigned count) {
  return source == 0x15 && destination != source &&
         ((selector == 8 && count == 16) || (selector == 12 && count == 4));
}

inline bool decodeReplyClock(const uint8_t* d, unsigned count, PacketClock& c) {
  if (count != 16 || !clockByte(d[1],59) || !clockByte(d[2],23) ||
      !clockByte(d[3],31,1) || !clockByte(d[4],12,1) || !clockByte(d[5],99)) return false;
  snprintf(c.date,sizeof(c.date),"20%02x-%02x-%02x",d[5],d[4],d[3]);
  // Only hour and minute were identified in this direction.
  snprintf(c.time,sizeof(c.time),"%02x:%02x",d[2],d[1]);
  return true;
}

inline bool replyTemperatureCandidate(uint8_t source, uint8_t destination, uint8_t selector,
                                      const uint8_t* data, unsigned count, double& value) {
  if (selector != 0x0c || !replyShape(source, destination, selector, count) ||
      data[0] != 6 || data[3] != 1) return false;
  const int16_t raw = static_cast<int16_t>(data[1] | (uint16_t(data[2]) << 8));
  if (raw == INT16_MIN) return false;
  value = raw / 256.0;
  return true;
}

// Offsets include the repeated selector in the 12-byte RF payload.
inline bool weatherCandidate(uint8_t destination, const uint8_t* d, unsigned count, double& value) {
  if (destination != 0x16 || count != 12 || d[0] != 2 ||
      !clockByte(d[2], 59) || !clockByte(d[3], 59) || !clockByte(d[4], 23) ||
      !clockByte(d[5], 31, 1) || !clockByte(d[6], 12, 1) || !clockByte(d[8], 99))
    return false;
  const int16_t raw = static_cast<int16_t>(d[9] | (uint16_t(d[10]) << 8));
  if (raw == INT16_MIN) return false;
  value = raw / 256.0;
  return true;
}
}
