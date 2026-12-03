#include "../src/packet_signal.h"
#include <cassert>

int main() {
  calorbridge::PacketSignal signal;
  const uint8_t display[] = {1, 2, 3, 0x44};
  const uint8_t receiver[] = {1, 2, 3, 0x15};
  const uint8_t neighbor[] = {1, 2, 4, 0x44};
  assert(signal.samples == 0 && signal.count == 0);
  assert(!signal.accept(true, display, neighbor, 0x15, -20));
  assert(signal.accept(true, display, display, 0x15, -81));
  assert(signal.accept(true, display, receiver, 0x44, -80));
  assert(!signal.accept(true, display, receiver, 0x26, -100));
  assert(signal.samples == 2 && signal.count == 2 && signal.averageDbm() == -81);
  for (int i = 0; i < 8; ++i) assert(signal.accept(true, display, display, 0x15, -60));
  assert(signal.samples == 8 && signal.count == 10 && signal.averageDbm() == -60);
  assert(signal.accept(false, display, neighbor, 0x15, -76));
  assert(signal.count == 11 && signal.averageDbm() == -62);
}
