#include "../src/weather_block.h"
#include <cassert>
#include <cstring>
int main() {
  calorbridge::PacketClock c;
  uint8_t reply[16] = {3,0x24,8,2,0x12,0x26};
  assert(calorbridge::replyShape(0x15,0x42,8,16));
  assert(calorbridge::replyShape(0x15,0x42,12,4));
  assert(!calorbridge::replyShape(0x42,0x15,8,16));
  assert(!calorbridge::replyShape(0x15,0x42,8,15));
  assert(calorbridge::decodeReplyClock(reply,16,c));
  assert(!strcmp(c.time,"08:24") && !strcmp(c.date,"2026-12-02"));
  reply[1]=0x60;
  assert(!calorbridge::decodeReplyClock(reply,16,c));
  uint8_t sample[] = {0,0,0x55,0x13,0x30,0x11,1,0x26};
  assert(calorbridge::decodePacketClock(0x15,sample,8,c));
  assert(!strcmp(c.time,"13:55:00") && !strcmp(c.date,"2026-11-30"));
  sample[2]=0x6a;
  assert(!calorbridge::decodePacketClock(0x15,sample,8,c));
  uint8_t frames[][12] = {
    {2,4,0x02,0x45,0x15,1,0x12,2,0x26,0xd3,5,0xfc},
    {2,4,0x56,0,0x16,1,0x12,2,0x26,0xab,5,0xfb},
    {2,4,0x58,0x15,0x16,1,0x12,2,0x26,0x80,5,0xfb},
    {2,4,0x52,0x30,0x18,1,0x12,2,0x26,0x91,4,0xfa}
  };
  double expected[] = {5.82421875, 5.66796875, 5.5, 4.56640625};
  double value;
  uint8_t returned[] = {6,0x80,5,1};
  assert(calorbridge::replyTemperatureCandidate(0x15,0x42,12,returned,4,value) && value == 5.5);
  returned[1]=0x40; returned[2]=4;
  assert(calorbridge::replyTemperatureCandidate(0x15,0x42,12,returned,4,value) && value == 4.25);
  returned[2]=0xff;
  assert(calorbridge::replyTemperatureCandidate(0x15,0x42,12,returned,4,value) && value == -0.75);
  assert(!calorbridge::replyTemperatureCandidate(0x42,0x15,12,returned,4,value));
  assert(!calorbridge::replyTemperatureCandidate(0x15,0x42,12,returned,3,value));
  returned[1]=0; returned[2]=0x80;
  assert(!calorbridge::replyTemperatureCandidate(0x15,0x42,12,returned,4,value));
  for (unsigned i=0; i<sizeof(frames)/sizeof(frames[0]); ++i) {
    assert(calorbridge::decodePacketClock(0x16,frames[i],12,c));
    assert(calorbridge::weatherCandidate(0x16, frames[i], 12, value));
    assert(value == expected[i]);
  }
  auto d = frames[0];
  assert(!calorbridge::weatherCandidate(0x15, d, 12, value));
  assert(!calorbridge::weatherCandidate(0x16, d, 11, value));
  d[9]=0x80; d[10]=0xfe;
  assert(calorbridge::weatherCandidate(0x16, d, 12, value) && value == -1.5);
  d[9]=0; d[10]=0x80;
  assert(!calorbridge::weatherCandidate(0x16, d, 12, value));
}
