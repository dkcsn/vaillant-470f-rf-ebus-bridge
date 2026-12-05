#include "../src/register_reply.h"
#include <cassert>

int main() {
  uint8_t displayWriteToBoiler[] = {9, 0x0e, 4, 0x0e, 0x30, 0, 0x2d};
  uint8_t truncatedWrite[] = {9, 0x0e, 4, 0x0e, 0x30, 0};
  uint8_t malformedWrite[] = {9, 0x0e, 3, 0x0e, 0x30, 0, 0x2d};
  assert(calorbridge::registerWrite(displayWriteToBoiler, sizeof(displayWriteToBoiler)));
  assert(!calorbridge::registerWrite(truncatedWrite, sizeof(truncatedWrite)));
  assert(!calorbridge::registerWrite(malformedWrite, sizeof(malformedWrite)));
  uint8_t b513Request[] = {0x13, 0x04, 3, 0x04, 0x35, 0};
  assert(calorbridge::registerMention(0x26, b513Request, sizeof(b513Request)));
  assert(calorbridge::registerMention(0x23, b513Request, sizeof(b513Request)));
  assert(!calorbridge::registerMention(0x26, b513Request, sizeof(b513Request) - 1));

  calorbridge::RegisterLookup lookup;
  uint8_t remote[] = {1, 2, 3, 0x42}, receiver[] = {1, 2, 3, 0x15};
  uint8_t request[] = {9, 0x29, 3, 0x29, 0x5a, 0};
  uint8_t reply[] = {9, 0x29, 3, 0x5a, 0, 9};
  auto received = [&](uint32_t t) { return lookup.observe(receiver, 0x42, reply, sizeof(reply), t); };
  assert(calorbridge::registerMention(0x15, request, sizeof(request)));
  assert(!calorbridge::registerMention(0x26, request, sizeof(request)));
  assert(!received(0));
  assert(lookup.standalone(receiver, 0x42, reply, sizeof(reply), 0));
  assert(!lookup.standalone(remote, 0x15, request, sizeof(request), 0));
  assert(!lookup.standalone(receiver, 0xfe, reply, sizeof(reply), 0));
  assert(!lookup.standalone(receiver, 0x42, reply, sizeof(reply) - 1, 0));
  assert(!lookup.observe(remote, 0x15, request, sizeof(request), 50));
  assert(!lookup.observe(receiver, 0x43, reply, sizeof(reply), 55));
  ++receiver[0]; assert(!received(60)); --receiver[0];
  ++reply[3]; assert(!received(60)); --reply[3];
  ++reply[4]; assert(!received(60)); --reply[4];
  ++reply[2]; assert(!received(60)); --reply[2];
  assert(received(67));
  assert(!received(68));
  assert(!lookup.standalone(receiver, 0x42, reply, sizeof(reply), 68));
  lookup.observe(remote, 0x15, request, sizeof(request), 70);
  assert(!received(271));
  assert(lookup.standalone(receiver, 0x42, reply, sizeof(reply), 271));
  lookup.observe(remote, 0x15, request, sizeof(request), UINT32_MAX-10);
  assert(received(6));

  lookup.arm(remote, 0x5a, 0, 100);
  assert(!lookup.observe(receiver, 0x43, reply, sizeof(reply), 110));
  assert(received(120));
  lookup.arm(remote, 0x5a, 0, 200);
  assert(!received(401));
}
