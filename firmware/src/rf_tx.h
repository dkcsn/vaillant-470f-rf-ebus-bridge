#pragma once

#include <stdint.h>

namespace calorbridge {

constexpr uint8_t kRfTxMaxPayload = 61;

// The receiver currently accepts B5 envelopes only. Keeping this validator
// separate from the radio driver prevents an arbitrary serial or web payload
// becoming a transmission candidate.
inline bool validExperimentalTxFrame(const uint8_t* frame, uint8_t length) {
  return frame && length >= 10 && length <= kRfTxMaxPayload &&
         frame[0] == 0xB5 && frame[6] == 0xB5;
}

struct ExperimentalTxState {
  uint32_t validationRejected = 0;
  uint32_t transportRejected = 0;
  uint32_t completed = 0;
  uint32_t fifoDrained = 0;
  uint32_t fifoUnderflow = 0;
  uint8_t lastFifoLoaded = 0;
  uint8_t lastFifoRemaining = 0;
  uint8_t lastEndState = 0;

  bool validate(const uint8_t* frame, uint8_t length) {
    if (validExperimentalTxFrame(frame, length)) return true;
    ++validationRejected;
    return false;
  }
};

}  // namespace calorbridge
