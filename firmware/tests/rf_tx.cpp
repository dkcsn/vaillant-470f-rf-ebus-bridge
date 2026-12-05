#include "../src/rf_tx.h"

#include <cassert>

int main() {
  calorbridge::ExperimentalTxState tx;
  const uint8_t valid[] = {0xB5, 1, 2, 3, 0xF1, 0x15, 0xB5, 9, 0x29, 0};
  const uint8_t wrongMarker[] = {0xB5, 1, 2, 3, 0xF1, 0x15, 0x16, 9, 0x29, 0};
  assert(tx.validate(valid, sizeof(valid)));
  assert(!tx.validate(wrongMarker, sizeof(wrongMarker)));
  assert(!tx.validate(valid, 9));
  assert(!tx.validate(nullptr, sizeof(valid)));
  assert(tx.validationRejected == 3);
}
