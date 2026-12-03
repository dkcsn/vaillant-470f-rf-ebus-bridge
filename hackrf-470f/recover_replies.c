/*
 * Search short windows around known 470f packets in signed 8-bit IQ at 2 MS/s.
 * Input: IQ path as argument, decode_cc1101 CSV on stdin. Emits compatible CSV.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WINDOW = 200000, DECIMATION = 4, SAMPLES = WINDOW / DECIMATION, MAX_FRAME = 64 };
static int8_t iq[2 * WINDOW];
static float real_part[SAMPLES], imag_part[SAMPLES], metric[SAMPLES];

struct detection {
    int sample, length;
    uint8_t bytes[MAX_FRAME];
    double samples_per_bit;
    int inverted;
};

// Slide a nearly one-symbol correlator across each FSK tone. The difference
// between the two energies is the bit decision and is independent of RF phase.
static void add_tone_energy(int count, double hz, int sign) {
    enum { WIDTH = 11 };
    const double angle = 2.0 * acos(-1.0) * hz / 500000.0;
    const double dx = cos(angle), dy = sin(angle);
    double u = 1, v = 0, sum_re = 0, sum_im = 0;
    double re_buffer[WIDTH] = {0}, im_buffer[WIDTH] = {0};
    for (int i = 0; i < count; ++i) {
        double re = real_part[i] * u + imag_part[i] * v;
        double im = imag_part[i] * u - real_part[i] * v;
        int slot = i % WIDTH;
        sum_re += re - re_buffer[slot];
        sum_im += im - im_buffer[slot];
        re_buffer[slot] = re;
        im_buffer[slot] = im;
        if (i >= WIDTH)
            metric[i - WIDTH / 2] += sign * (sum_re * sum_re + sum_im * sum_im);
        double next_u = u * dx - v * dy;
        v = v * dx + u * dy;
        u = next_u;
    }
}

static int read_frame(int count, struct detection *hit) {
    uint16_t crc = 0xffff, pn9 = 0x1ff;
    int length = 1;
    for (int k = 0; k < length; ++k) {
        int symbol = 32 + k * 8;
        if (hit->sample + (symbol + 8) * hit->samples_per_bit >= count) return 0;
        uint8_t value = 0;
        for (int j = 0; j < 8; ++j) {
            int idx = hit->sample + (int)lrint((symbol + j) * hit->samples_per_bit);
            value = (value << 1) | ((metric[idx] > 0) ^ hit->inverted);
        }
        value ^= (uint8_t)pn9;
        hit->bytes[k] = value;
        for (int j = 0; j < 8; ++j)
            pn9 = (pn9 >> 1) | (((pn9 ^ (pn9 >> 5)) & 1) << 8);
        if (k == 0) {
            if (value < 10 || value > 61) return 0;
            length = value + 3;
        }
        if (k == 1 && value != 0xb5) return 0;
        if (k < length - 2) {
            crc ^= (uint16_t)value << 8;
            for (int j = 0; j < 8; ++j)
                crc = (crc << 1) ^ ((crc & 0x8000) ? 0x8005 : 0);
        }
    }
    hit->length = length;
    return crc == ((hit->bytes[length-2] << 8) | hit->bytes[length-1]);
}

static int refine_sync(int count, int anchor, int inverted, struct detection *hit) {
    hit->inverted = inverted;
    for (int offset = -4; offset <= 4; offset += 2) {
        hit->sample = anchor + offset;
        if (hit->sample < 0) continue;
        for (int rate = 0; rate <= 10; ++rate) {
            hit->samples_per_bit = 12.90 + rate * 0.025;
            if (read_frame(count, hit)) return 1;
        }
    }
    return 0;
}

static int load_window(FILE *file, int64_t start) {
    if (fseeko(file, start * 2, SEEK_SET) != 0) return 0;
    int count = (int)fread(iq, 2, WINDOW, file) / DECIMATION;
    if (!count) return 0;
    double mean_re = 0, mean_im = 0;
    for (int i = 0; i < count; ++i) {
        int re = 0, im = 0;
        for (int j = 0; j < DECIMATION; ++j) {
            int at = (i * DECIMATION + j) * 2;
            re += iq[at];
            im += iq[at + 1];
        }
        mean_re += real_part[i] = re;
        mean_im += imag_part[i] = im;
    }
    for (int i = 0; i < count; ++i) {
        real_part[i] -= mean_re / count;
        imag_part[i] -= mean_im / count;
    }
    return count;
}

static int compare_time(const void *a, const void *b) {
    return ((const struct detection *)a)->sample - ((const struct detection *)b)->sample;
}

static int scan(int count, struct detection *hits, int capacity) {
    int used = 0;
    for (int center = -48000; center <= 48000; center += 8000) {
        memset(metric, 0, count * sizeof(*metric));
        add_tone_energy(count, center + 20600, 1);
        add_tone_energy(count, center - 20600, -1);
        for (int phase = 0; phase < 13; phase += 2) {
            uint32_t sync = 0;
            for (int i = phase; i + 110 * 13 < count; i += 13) {
                sync = (sync << 1) | (metric[i] > 0);
                int errors = __builtin_popcount(sync ^ 0xd391d391u);
                if (i < 31 * 13 || (errors > 3 && errors < 29)) continue;
                struct detection hit;
                if (!refine_sync(count, i - 31 * 13, errors > 16, &hit)) continue;
                int j = 0;
                for (; j < used; ++j)
                    if (abs(hits[j].sample - hit.sample) < 500 && hits[j].length == hit.length &&
                        !memcmp(hits[j].bytes, hit.bytes, hit.length)) break;
                if (j == used && used < capacity) hits[used++] = hit;
            }
        }
    }
    qsort(hits, used, sizeof(*hits), compare_time);
    return used;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s CAPTURE.cs8 < packet-times.csv\n", argv[0]);
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) { perror(argv[1]); return 1; }
    puts("seconds,bitrate,inverted,frame,kind,value,offset_hz");
    char line[1024];
    double previous = -1;
    while (fgets(line, sizeof(line), stdin)) {
        char *end;
        double seconds = strtod(line, &end);
        if (end == line || seconds < 0 || !isfinite(seconds)) continue;
        int64_t start = llrint(seconds * 2000000) - 2000;
        if (start < 0) start = 0;
        int count = load_window(file, start);
        struct detection hits[64];
        int used = scan(count, hits, 64);
        for (int i = 0; i < used; ++i) {
            struct detection *hit = hits + i;
            double t = start / 2000000.0 + hit->sample / 500000.0;
            if (t <= previous + 0.001) continue;
            previous = t;
            printf("%.6f,%.2f,%d,", t, 500000 / hit->samples_per_bit, hit->inverted);
            for (int j = 0; j < hit->length; ++j) printf("%02x", hit->bytes[j]);
            // Lookups and replies are classified by rf_to_json from the frame.
            puts(",unknown,,");
        }
    }
    fclose(file);
    return 0;
}
