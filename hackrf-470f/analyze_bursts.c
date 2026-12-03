#include <fftw3.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    enum { bins = 2048 };
    if (argc != 4) {
        fprintf(stderr, "usage: %s FILE START_SECONDS DURATION_SECONDS\n", argv[0]);
        return 2;
    }

    const double sample_rate = 2000000.0;
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        perror(argv[1]);
        return 1;
    }

    double start = strtod(argv[2], NULL);
    double duration = strtod(argv[3], NULL);
    if (fseeko(file, (off_t)(start * sample_rate * 2), SEEK_SET) != 0) {
        perror("seek");
        fclose(file);
        return 1;
    }

    int8_t samples[2 * bins];
    fftw_complex input[bins], output[bins];
    fftw_plan plan = fftw_plan_dft_1d(bins, input, output, FFTW_FORWARD, FFTW_ESTIMATE);
    long blocks = (long)(duration * sample_rate / bins);

    puts("seconds,offset_hz,peak_db,mean_db");
    for (long block = 0; block < blocks && fread(samples, 1, sizeof(samples), file) == sizeof(samples); block++) {
        double mean = 0.0;
        for (int index = 0; index < bins; index++) {
            double real = samples[2 * index];
            double imag = samples[2 * index + 1];
            double window = 0.5 - 0.5 * cos(2.0 * M_PI * index / (bins - 1));
            input[index][0] = real * window;
            input[index][1] = imag * window;
            mean += real * real + imag * imag;
        }
        fftw_execute(plan);

        double strongest = 0.0;
        int strongest_bin = 0;
        for (int index = 1; index < bins; index++) {
            int signed_bin = index < bins / 2 ? index : index - bins;
            if (abs(signed_bin) > bins / 4) continue;
            double power = output[index][0] * output[index][0] + output[index][1] * output[index][1];
            if (power > strongest) {
                strongest = power;
                strongest_bin = signed_bin;
            }
        }
        printf("%.6f,%.1f,%.2f,%.2f\n",
               start + block * bins / sample_rate,
               strongest_bin * sample_rate / bins,
               10.0 * log10(strongest + 1.0),
               10.0 * log10(mean / bins + 1.0));
    }

    fftw_destroy_plan(plan);
    fclose(file);
    return 0;
}
