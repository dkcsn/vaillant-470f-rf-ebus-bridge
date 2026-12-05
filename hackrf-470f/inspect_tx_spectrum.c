/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Small dependency-free IQ inspector for a 2 MS/s signed-IQ HackRF capture.
 * It is deliberately intended for the short active-test captures: report the
 * total window energy and strongest FFT bin for every 1.024 ms window, then
 * filter high-energy windows with awk or another analysis tool.
 */
#include <complex.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { kFftSize = 2048 };

static void fft(double complex *values) {
  for (unsigned i = 1, j = 0; i < kFftSize; ++i) {
    unsigned bit = kFftSize >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      const double complex temp = values[i];
      values[i] = values[j];
      values[j] = temp;
    }
  }
  for (unsigned width = 2; width <= kFftSize; width <<= 1) {
    const double angle = -2.0 * M_PI / width;
    const double complex step = cos(angle) + I * sin(angle);
    for (unsigned offset = 0; offset < kFftSize; offset += width) {
      double complex twiddle = 1.0;
      for (unsigned index = 0; index < width / 2; ++index) {
        const double complex even = values[offset + index];
        const double complex odd = twiddle * values[offset + index + width / 2];
        values[offset + index] = even + odd;
        values[offset + index + width / 2] = even - odd;
        twiddle *= step;
      }
    }
  }
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "Usage: %s CAPTURE.cs8\n", argv[0]);
    return 2;
  }
  FILE *input = fopen(argv[1], "rb");
  if (!input) {
    perror(argv[1]);
    return 1;
  }
  int8_t samples[2 * kFftSize];
  double complex spectrum[kFftSize];
  unsigned long long window = 0;
  puts("seconds,mean_power_dbfs,peak_power_dbfs,peak_offset_hz");
  while (fread(samples, 1, sizeof(samples), input) == sizeof(samples)) {
    double total = 0.0;
    for (unsigned i = 0; i < kFftSize; ++i) {
      const double real = samples[2 * i];
      const double imag = samples[2 * i + 1];
      total += real * real + imag * imag;
      const double phase = 2.0 * M_PI * i / (kFftSize - 1);
      const double hann = 0.5 - 0.5 * cos(phase);
      spectrum[i] = hann * (real + I * imag);
    }
    fft(spectrum);
    unsigned peak = 0;
    double peakPower = 0.0;
    for (unsigned i = 1; i < kFftSize; ++i) {
      const double power = creal(spectrum[i]) * creal(spectrum[i]) +
                           cimag(spectrum[i]) * cimag(spectrum[i]);
      if (power > peakPower) {
        peakPower = power;
        peak = i;
      }
    }
    const int signedBin = peak < kFftSize / 2 ? (int)peak : (int)peak - kFftSize;
    printf("%.6f,%.2f,%.2f,%d\n", window * kFftSize / 2000000.0,
           10.0 * log10(total / (2.0 * kFftSize) + 1e-12),
           10.0 * log10(peakPower / (kFftSize * kFftSize) + 1e-12),
           signedBin * (2000000 / kFftSize));
    ++window;
  }
  fclose(input);
  return 0;
}
