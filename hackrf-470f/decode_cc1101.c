#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SAMPLE_RATE = 2000000, MAX_FRAME = 66 };
static double last_printed_time = -1.0;
static uint8_t last_printed_frame[MAX_FRAME];
static int last_printed_length = 0;
static int weak_scan = 0;

static uint16_t crc16_8005(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xffff;
    for (size_t index = 0; index < length; index++) {
        for (int bit = 7; bit >= 0; bit--) {
            int feedback = ((data[index] >> bit) & 1) ^ ((crc >> 15) & 1);
            crc <<= 1;
            if (feedback) crc ^= 0x8005;
        }
    }
    return crc;
}

static uint8_t pn9_byte(uint16_t *state)
{
    uint8_t value = *state & 0xff;
    for (int bit = 0; bit < 8; bit++) {
        int feedback = ((*state & 1) ^ ((*state >> 5) & 1));
        *state = (*state >> 1) | (feedback << 8);
    }
    return value;
}

static int bit_at(const float *frequency, int count, double start, double samples_per_bit)
{
    int from = (int)(start + samples_per_bit * 0.20);
    int to = (int)(start + samples_per_bit * 0.80);
    if (from < 0 || to > count || from >= to) return -1;
    double sum = 0.0;
    for (int index = from; index < to; index++) sum += frequency[index];
    return sum >= 0.0;
}

static double symbol_mean(const float *frequency, int count, double start,
                          double samples_per_bit)
{
    int from = (int)(start + samples_per_bit * 0.20);
    int to = (int)(start + samples_per_bit * 0.80);
    if (from < 0 || to > count || from >= to) return 0.0;
    double sum = 0.0;
    for (int index = from; index < to; index++) sum += frequency[index];
    return sum / (to - from);
}

static uint8_t byte_at(const float *frequency, int count, double start,
                       double samples_per_bit, int invert)
{
    uint8_t value = 0;
    for (int bit = 0; bit < 8; bit++) {
        int decoded = bit_at(frequency, count, start + bit * samples_per_bit,
                             samples_per_bit);
        if (invert) decoded = !decoded;
        value = (value << 1) | (decoded & 1);
    }
    return value;
}

static int try_frame(const float *frequency, int count, double sync_start,
                     double samples_per_bit, int invert, uint8_t *frame,
                     int *frame_length)
{
    double data_start = sync_start + 32.0 * samples_per_bit;
    uint16_t pn9 = 0x1ff;
    uint8_t length_air = byte_at(frequency, count, data_start, samples_per_bit, invert);
    uint8_t length = length_air ^ pn9_byte(&pn9);
    if (length < 1 || length > 61) return 0;
    int total = length + 3;
    if (data_start + total * 8.0 * samples_per_bit >= count) return 0;
    frame[0] = length;
    for (int index = 1; index < total; index++) {
        uint8_t air = byte_at(frequency, count,
                              data_start + index * 8.0 * samples_per_bit,
                              samples_per_bit, invert);
        frame[index] = air ^ pn9_byte(&pn9);
    }
    uint16_t expected = crc16_8005(frame, length + 1);
    uint16_t received = ((uint16_t)frame[length + 1] << 8) | frame[length + 2];
    if (expected != received) return 0;
    *frame_length = total;
    return 1;
}

static int sync_score(const float *frequency, int count, double start,
                      double samples_per_bit, int invert)
{
    const uint32_t sync = 0xd391d391;
    int score = 0;
    for (int bit = 0; bit < 32; bit++) {
        int actual = bit_at(frequency, count, start + bit * samples_per_bit,
                            samples_per_bit);
        if (actual < 0) return -1000;
        if (invert) actual = !actual;
        int expected = (sync >> (31 - bit)) & 1;
        score += actual == expected ? 1 : -1;
    }
    return score;
}

static int scan_event(float *frequency, int count, int event_from, int event_to,
                      double absolute_start, double carrier_offset_hz)
{
    const double nominal = (double)SAMPLE_RATE / 38400.0;
    uint8_t frame[MAX_FRAME];
    for (double coarse = event_from; coarse + 40 * nominal < event_to; coarse += 4.0) {
        for (int coarse_invert = 0; coarse_invert <= 1; coarse_invert++) {
            if (sync_score(frequency, count, coarse, nominal, coarse_invert) < 24)
                continue;
            for (double rate_scale = 0.985; rate_scale <= 1.015; rate_scale += 0.0025) {
                double samples_per_bit = nominal * rate_scale;
                for (int invert = 0; invert <= 1; invert++) {
                    for (double start = coarse - nominal; start <= coarse + nominal;
                         start += 1.0) {
                        if (sync_score(frequency, count, start, samples_per_bit, invert) < 28)
                            continue;
                        int frame_length = 0;
                        if (!try_frame(frequency, count, start, samples_per_bit, invert,
                                       frame, &frame_length))
                            continue;
                        double frame_time = absolute_start + start / SAMPLE_RATE;
                        if (last_printed_time >= 0.0 &&
                            fabs(frame_time - last_printed_time) < 0.02 &&
                            frame_length == last_printed_length &&
                            memcmp(frame, last_printed_frame, frame_length) == 0)
                            return 1;
                        double low_sum = 0.0, high_sum = 0.0;
                        int low_count = 0, high_count = 0;
                        int measured_bits = 32 + frame_length * 8;
                        uint8_t air[MAX_FRAME];
                        uint16_t measurement_pn9 = 0x1ff;
                        for (int index = 0; index < frame_length; index++)
                            air[index] = frame[index] ^ pn9_byte(&measurement_pn9);
                        for (int bit = 0; bit < measured_bits; bit++) {
                            double mean = symbol_mean(frequency, count,
                                                      start + bit * samples_per_bit,
                                                      samples_per_bit);
                            int decoded_bit;
                            if (bit < 32)
                                decoded_bit = (0xd391d391U >> (31 - bit)) & 1;
                            else {
                                int data_bit = bit - 32;
                                decoded_bit = (air[data_bit / 8] >>
                                               (7 - data_bit % 8)) & 1;
                            }
                            int high = invert ? !decoded_bit : decoded_bit;
                            if (!high) {
                                low_sum += mean;
                                low_count++;
                            } else {
                                high_sum += mean;
                                high_count++;
                            }
                        }
                        double residual = 0.0;
                        if (low_count && high_count)
                            residual = 0.5 * (low_sum / low_count + high_sum / high_count);
                        double measured_offset_hz = carrier_offset_hz +
                            residual * SAMPLE_RATE / (2.0 * M_PI);
                        printf("%.6f,%.2f,%d,", frame_time,
                               SAMPLE_RATE / samples_per_bit, invert);
                        for (int index = 0; index < frame_length; index++)
                            printf("%02x", frame[index]);
                        if (frame_length >= 16 &&
                            (frame[8] == 0x09 || frame[8] == 0x13) &&
                            frame[10] == 0x03 && frame[9] == frame[11]) {
                            printf(",register_read,0x%02X/0x%02X",
                                   frame[12], frame[13]);
                        } else if (frame_length >= 17 && frame[8] == 0x09 &&
                                   frame[9] == 0x0e && frame[11] == 0x0e) {
                            printf(",register_value,0x%02X/0x%02X=",
                                   frame[12], frame[13]);
                            for (int index = 14; index <= frame[0]; index++)
                                printf("%02X", frame[index]);
                        } else if (frame_length == 14 && frame[0] == 0x0b &&
                                   frame[8] == 0x16 &&
                                   ((frame[9] == 0x08 && frame[11] == 0x08) ||
                                    (frame[9] == 0x0c && frame[11] == 0x0c))) {
                            printf(",transport_keepalive,");
                        } else if (frame_length == 16 && frame[6] == 0xfe && frame[7] == 0xb5 &&
                                   !(frame[12] == 0 && frame[13] == 0x80) && frame[8] == 0x16 &&
                                   frame[9] == 0x01 && frame[10] == 0x03 &&
                                   frame[11] == 0x01) {
                            int16_t raw = (int16_t)((uint16_t)frame[12] |
                                                   ((uint16_t)frame[13] << 8));
                            printf(",b516_outside_temperature,%.4f", raw / 256.0);
                        } else if (frame_length == 17 && frame[0] == 0x0e &&
                            frame[8] == 0x16 && frame[9] == 0x05 &&
                            frame[10] == 0x04 && frame[11] == 0x05) {
                            uint32_t raw = (uint32_t)frame[12] |
                                           ((uint32_t)frame[13] << 8) |
                                           ((uint32_t)frame[14] << 16);
                            printf(",b516_group_05_raw,%u", raw);
                        } else if (frame_length == 17 && frame[0] == 0x0e &&
                                   frame[8] == 0x16 && frame[9] == 0x09 &&
                                   frame[10] == 0x04 && frame[11] == 0x09) {
                            uint32_t raw = (uint32_t)frame[12] |
                                           ((uint32_t)frame[13] << 8) |
                                           ((uint32_t)frame[14] << 16);
                            printf(",b516_group_09_raw,%u", raw);
                        } else if (frame_length >= 14 && frame[8] == 0x16 &&
                                   frame[10] >= 1 && frame_length == frame[10] + 13 &&
                                   (frame[9] == frame[11] ||
                                    (frame[1] == 0xb5 && frame[5] == 0x15 && frame[6] != 0x15 &&
                                     frame[7] == 0xb5 && ((frame[9] == 8 && frame[10] == 16) ||
                                     (frame[9] == 12 && frame[10] == 4))))) {
                            printf(",b516_group,selector=0x%02X data=", frame[9]);
                            for (int index = 11; index < 11 + frame[10]; ++index)
                                printf("%02X", frame[index]);
                        } else if (frame_length == 14 && frame[0] == 0x0b &&
                                   frame[6] == 0x08 && frame[8] == 0x11 &&
                                   frame[9] == 0x00 && frame[10] == 0x01 &&
                                   frame[11] == 0x00) {
                            printf(",boiler_status00_request,");
                        } else if (frame_length == 14 && frame[0] == 0x0b &&
                                   frame[6] == 0x26 && frame[8] == 0x04 &&
                                   frame[10] == 0x01 && frame[9] == frame[11]) {
                            printf(",b504_group_request,0x%02X", frame[11]);
                        } else {
                            printf(",,");
                        }
                        printf(",%.1f", measured_offset_hz);
                        putchar('\n');
                        last_printed_time = frame_time;
                        last_printed_length = frame_length;
                        memcpy(last_printed_frame, frame, frame_length);
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

static void scan_window(float *frequency, const float *power, int count,
                        double absolute_start)
{
    enum { GROUP = 20 };
    int groups = count / GROUP;
    int active_start = -1;
    int last_active = -1;
    for (int group = 0; group <= groups; group++) {
        double average_power = 0.0;
        if (group < groups) {
            for (int index = group * GROUP; index < (group + 1) * GROUP; index++)
                average_power += power[index];
            average_power /= GROUP;
        }
        const double gate = weak_scan ? 5.0 : 350.0;
        if (group < groups && average_power > gate) {
            if (active_start < 0) active_start = group;
            last_active = group;
        }
        if (active_start >= 0 && (group == groups || group - last_active > 8)) {
            int from = active_start * GROUP - 5000;
            int to = (last_active + 1) * GROUP + 5000;
            if (from < 0) from = 0;
            if (to > count) to = count;
            if (to - from > 2500) {
                double center = 0.0;
                int center_count = 0;
                for (int index = from; index < to; index++) {
                    if (power[index] > gate) {
                        center += frequency[index];
                        center_count++;
                    }
                }
                if (center_count) center /= center_count;
                for (int index = from; index < to; index++) frequency[index] -= center;
                scan_event(frequency, count, from, to, absolute_start,
                           center * SAMPLE_RATE / (2.0 * M_PI));
                for (int index = from; index < to; index++) frequency[index] += center;
            }
            active_start = -1;
            last_active = -1;
        }
    }
}

int main(int argc, char **argv)
{
    weak_scan = argc == 3 && strcmp(argv[2], "--weak") == 0;
    if (argc != 2 && !weak_scan) {
        fprintf(stderr, "usage: %s FILE [--weak]\n", argv[0]);
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) {
        perror(argv[1]);
        return 1;
    }

    enum { WINDOW = 40000, OVERLAP = 8000 };
    int8_t iq[2 * WINDOW];
    float frequency[WINDOW];
    float power[WINDOW];
    long long sample_base = 0;
    int carry = 0;
    puts("seconds,bitrate,inverted,frame,kind,value,offset_hz");
    while (1) {
        size_t wanted = 2 * (WINDOW - carry);
        size_t got = fread(iq + 2 * carry, 1, wanted, file);
        int samples = carry + (int)(got / 2);
        if (samples < 2) break;

        double dc_i = 0.0, dc_q = 0.0;
        for (int index = 0; index < samples; index++) {
            dc_i += iq[2 * index];
            dc_q += iq[2 * index + 1];
        }
        dc_i /= samples;
        dc_q /= samples;
        frequency[0] = 0.0f;
        power[0] = 0.0f;
        double mean_frequency = 0.0;
        double sum_i = 0, sum_q = 0, prev_i = 0, prev_q = 0;
        for (int index = 1; index < samples; index++) {
            double pi = iq[2 * (index - 1)] - dc_i;
            double pq = iq[2 * (index - 1) + 1] - dc_q;
            double ci = iq[2 * index] - dc_i;
            double cq = iq[2 * index + 1] - dc_q;
            if (weak_scan) {
                // Narrow the 2 MHz capture before the nonlinear FM discriminator.
                sum_i += ci; sum_q += cq;
                if (index > 12) {
                    sum_i -= iq[2 * (index - 12)] - dc_i;
                    sum_q -= iq[2 * (index - 12) + 1] - dc_q;
                }
                pi = prev_i; pq = prev_q;
                ci = prev_i = sum_i / 12;
                cq = prev_q = sum_q / 12;
            }
            double cross = pi * cq - pq * ci;
            double dot = pi * ci + pq * cq;
            frequency[index] = (float)atan2(cross, dot);
            power[index] = (float)(ci * ci + cq * cq);
            mean_frequency += frequency[index];
        }
        mean_frequency /= samples - 1;
        for (int index = 0; index < samples; index++)
            frequency[index] -= (float)mean_frequency;

        scan_window(frequency, power, samples, (double)sample_base / SAMPLE_RATE);

        if (samples <= OVERLAP) break;
        memmove(iq, iq + 2 * (samples - OVERLAP), 2 * OVERLAP);
        sample_base += samples - OVERLAP;
        carry = OVERLAP;
        if (got < wanted) break;
    }
    fclose(file);
    return 0;
}
