#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 4 || argc > 5) {
        fprintf(stderr, "usage: %s FILE START_SECONDS DURATION_SECONDS [DECIMATION]\n", argv[0]);
        return 2;
    }

    const double sample_rate = 2000000.0;
    int decimation = argc == 5 ? atoi(argv[4]) : 20;
    if (decimation < 1) decimation = 1;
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

    long sample_count = (long)(duration * sample_rate);
    long dc_samples = sample_count / 6;
    if (dc_samples > 4000) dc_samples = 4000;
    double dc_i = 0.0, dc_q = 0.0;
    int8_t dc_pair[2];
    for (long sample = 0; sample < dc_samples && fread(dc_pair, 1, 2, file) == 2; sample++) {
        dc_i += dc_pair[0];
        dc_q += dc_pair[1];
    }
    dc_i /= dc_samples;
    dc_q /= dc_samples;
    fseeko(file, (off_t)(start * sample_rate * 2), SEEK_SET);
    int8_t pair[2];
    double previous_i = 0.0, previous_q = 0.0;
    int have_previous = 0;
    double cross_sum = 0.0, dot_sum = 0.0, power_sum = 0.0;
    int group_count = 0;

    puts("microseconds,frequency_hz,power");
    for (long sample = 0; sample < sample_count && fread(pair, 1, 2, file) == 2; sample++) {
        double i = pair[0] - dc_i, q = pair[1] - dc_q;
        if (have_previous) {
            cross_sum += previous_i * q - previous_q * i;
            dot_sum += previous_i * i + previous_q * q;
            power_sum += i * i + q * q;
            group_count++;
        }
        previous_i = i;
        previous_q = q;
        have_previous = 1;

        if (group_count == decimation) {
            double frequency = atan2(cross_sum, dot_sum) * sample_rate / (2.0 * M_PI);
            printf("%.1f,%.1f,%.1f\n", sample * 1000000.0 / sample_rate, frequency, power_sum / group_count);
            cross_sum = dot_sum = power_sum = 0.0;
            group_count = 0;
        }
    }

    fclose(file);
    return 0;
}
