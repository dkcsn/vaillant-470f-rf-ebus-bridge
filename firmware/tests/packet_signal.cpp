#include "../src/packet_signal.h"
#include <cassert>

int main() {
  calorbridge::PacketSignal signal;
  assert(signal.samples == 0 && signal.count == 0);
  signal.record(-81);
  signal.record(-80);
  assert(signal.samples == 2 && signal.count == 2 && signal.averageDbm() == -81);
  for (int i = 0; i < 8; ++i) signal.record(-60);
  assert(signal.samples == 8 && signal.count == 10 && signal.averageDbm() == -60);
  signal.record(-76);
  assert(signal.count == 11 && signal.averageDbm() == -62);
}
