#include <fftw3.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>

int main(void) {
    enum { bins = 1024 };
    int8_t samples[2*bins];
    fftw_complex input[bins], output[bins];
    fftw_plan plan = fftw_plan_dft_1d(bins, input, output, FFTW_FORWARD, FFTW_ESTIMATE);
    double strongest = 0, frequency = 0, seconds = 0;
    int block = 0;
    while (fread(samples, 1, sizeof(samples), stdin) == sizeof(samples)) {
        for (int index = 0; index < bins; index++) {
            double window = 0.5 - 0.5*cos(6.28318530718*index/bins);
            input[index][0] = samples[2*index]*window;
            input[index][1] = samples[2*index+1]*window;
        }
        fftw_execute(plan);
        for (int index = 0; index < bins; index++) {
            double offset = (index < bins/2 ? index : index-bins)*8.0/bins;
            double power = output[index][0]*output[index][0]+output[index][1]*output[index][1];
            if (block > 800 && fabs(offset) > 0.03 && fabs(offset) < 1.5 && power > strongest) {
                strongest = power;
                frequency = 868.5 + offset;
                seconds = block*bins/8e6;
            }
        }
        block++;
    }
    printf("Strongest individual bin within search: %.4f MHz at %.3f s\n",frequency,seconds);
    fftw_destroy_plan(plan);
}
