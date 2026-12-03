#include "../src/display_identity.h"
#include <cassert>

int main() {
  using namespace calorbridge;
  DisplayIdentity display;
  uint8_t peer[] = {1, 2, 3, 0x42}, receiver[] = {1, 2, 3, 0x15};
  uint8_t other[] = {1, 2, 4, 0x15};
  uint8_t read[] = {9, 0x29, 3, 0x29, 0x5a, 0};
  uint8_t reply[] = {9, 0x29, 3, 0x5a, 0, 9};
  display.observe(receiver, 0xfe, reply, sizeof(reply));
  display.observe(receiver, 0x42, reply, sizeof(reply)-1);
  assert(!display.seen);
  display.observe(receiver, 0x42, reply, sizeof(reply));
  display.observe(peer, 0x15, read, sizeof(read));
  assert(display.seen && !display.ambiguous && !memcmp(display.id, peer, 4));
  assert(identityMatches(peer, peer, 0x15));
  assert(identityMatches(peer, receiver, 0x42));
  assert(!identityMatches(peer, receiver, 0x45));
  assert(!identityMatches(peer, other, 0x42));
  display.observe(receiver, 0x45, reply, sizeof(reply));
  assert(display.ambiguous);
}
