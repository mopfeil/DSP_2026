/*
 * burst_spectrum.h -- Sheet 5, Exercise 5.2 (given, no TODO)
 *
 * Small frequency analyser for short bursts in a recorded block. Used by
 * sheet05_alias_uno and sheet05_alias_esp32; runs on the Uno (float only,
 * no big buffers) and on the ESP32.
 *
 * Recorded sample format (one uint16_t per sample):
 *   bits 0..11  ADC code (Uno: 10 bit, ESP32: 12 bit)
 *   bit 14      KNK  (ground truth: knock burst active)
 *   bit 15      TDC  (first sample after a combustion TDC)
 *
 * add_burst_power_spectrum() evaluates |sum x[n] exp(-j 2 pi f n / fs)|^2
 * of the mean-free segment on a grid of frequencies 0..fs/2 and adds it to
 * an accumulator (this is the DTFT of Sheet 6; here it is a black-box
 * frequency analyser). Averaging over many bursts smooths the spectrum.
 */
#ifndef BURST_SPECTRUM_H
#define BURST_SPECTRUM_H

#include <Arduino.h>
#include <math.h>

#define ADC_CODE_BITS_MASK 0x0FFF
#define KNK_FLAG_BIT       0x4000
#define TDC_FLAG_BIT       0x8000

/* frequency of grid point i: 0 .. fs/2 in (number_of_frequencies - 1) steps */
static inline float grid_frequency_hz(int frequency_index, int number_of_frequencies, float sampling_rate_hz)
{
    return 0.5f * sampling_rate_hz * frequency_index / (number_of_frequencies - 1);
}

/* The phasor exp(-j w n) is advanced by one complex multiplication per
   sample instead of calling cos/sin per sample: the Uno has no FPU, and
   for segments of < 100 samples the float rounding stays negligible.    */
static inline void add_burst_power_spectrum(const volatile uint16_t *recorded_samples, int first_sample, int segment_length,
                                     float sampling_rate_hz, float *power_accumulator, int number_of_frequencies)
{
    float segment_mean = 0.0f;
    int sample_index, frequency_index;

    /* mean of the segment (the ADC offset would dominate the 0 Hz bin) */
    for (sample_index = 0; sample_index < segment_length; sample_index++) {
        segment_mean += recorded_samples[first_sample + sample_index] & ADC_CODE_BITS_MASK;
    }
    segment_mean /= segment_length;

    for (frequency_index = 0; frequency_index < number_of_frequencies; frequency_index++) {
        /* normalised angular frequency of this grid point, rad per sample */
        float omega = 2.0f * (float)M_PI * grid_frequency_hz(frequency_index, number_of_frequencies, sampling_rate_hz) / sampling_rate_hz;
        /* exp(-j omega) = rotation of the phasor per sample */
        float step_re = cosf(omega);
        float step_im = -sinf(omega);
        float phasor_re = 1.0f;         /* exp(-j omega n), starts at n = 0 */
        float phasor_im = 0.0f;
        float sum_re = 0.0f;
        float sum_im = 0.0f;
        for (sample_index = 0; sample_index < segment_length; sample_index++) {
            /* mean-free sample: flag bits masked off */
            float value = (recorded_samples[first_sample + sample_index] & ADC_CODE_BITS_MASK) - segment_mean;
            /* sum += value * phasor, then phasor *= step (complex) */
            float next_phasor_re = phasor_re * step_re - phasor_im * step_im;
            sum_re += value * phasor_re;
            sum_im += value * phasor_im;
            phasor_im = phasor_re * step_im + phasor_im * step_re;
            phasor_re = next_phasor_re;
        }
        /* |sum|^2 added to the running total of this frequency */
        power_accumulator[frequency_index] += sum_re * sum_re + sum_im * sum_im;
    }
}

/* The (up to) 3 largest local maxima above 20 % of the largest value. */
static inline void print_spectral_peaks(const float *power_accumulator, int number_of_frequencies, float sampling_rate_hz)
{
    int best_peaks[3] = {-1, -1, -1};   /* grid indices, best first; -1 = empty */
    int frequency_index, rank, shift;
    float largest_power = 0.0f;

    /* largest value: reference for the 20 % threshold and the percentages */
    for (frequency_index = 0; frequency_index < number_of_frequencies; frequency_index++) {
        if (power_accumulator[frequency_index] > largest_power) largest_power = power_accumulator[frequency_index];
    }
    if (largest_power <= 0.0f) {        /* no burst analysed yet */
        Serial.println(F(" none"));
        return;
    }

    for (frequency_index = 0; frequency_index < number_of_frequencies; frequency_index++) {
        float here = power_accumulator[frequency_index];
        /* not smaller than the left neighbour, larger than the right one */
        bool is_local_maximum = (frequency_index == 0 || here >= power_accumulator[frequency_index - 1]) &&
                                (frequency_index == number_of_frequencies - 1 || here > power_accumulator[frequency_index + 1]);
        if (!is_local_maximum || here < 0.2f * largest_power) continue;
        /* insert into the sorted top-3 list */
        for (rank = 0; rank < 3; rank++) {
            if (best_peaks[rank] < 0 || here > power_accumulator[best_peaks[rank]]) {
                /* move the weaker entries one place down */
                for (shift = 2; shift > rank; shift--) {
                    best_peaks[shift] = best_peaks[shift - 1];
                }
                best_peaks[rank] = frequency_index;
                break;
            }
        }
    }

    /* print "frequency (percent of the largest)" for every peak found */
    for (rank = 0; rank < 3 && best_peaks[rank] >= 0; rank++) {
        Serial.print(F("  "));
        Serial.print(grid_frequency_hz(best_peaks[rank], number_of_frequencies, sampling_rate_hz), 0);
        Serial.print(F(" Hz ("));
        Serial.print(100.0f * power_accumulator[best_peaks[rank]] / largest_power, 0);
        Serial.print(F(" %)"));
    }
    Serial.println();
}

/* Text oscilloscope: one line per sample, '*' at the code relative to the
   mean of the shown samples, '|' marks the mean. 'K' = KNK pin HIGH.     */
static inline void print_samples_as_bars(const volatile uint16_t *recorded_samples, int first_sample, int number_of_samples)
{
    const int half_width_chars = 30;    /* column of the mean */
    float mean_code = 0.0f;
    float largest_deviation = 1.0f;     /* at least 1: no division by 0 */
    int sample_index, column;

    /* mean and largest deviation from it set the horizontal scale */
    for (sample_index = 0; sample_index < number_of_samples; sample_index++) {
        mean_code += recorded_samples[first_sample + sample_index] & ADC_CODE_BITS_MASK;
    }
    mean_code /= number_of_samples;
    for (sample_index = 0; sample_index < number_of_samples; sample_index++) {
        float deviation = fabsf((recorded_samples[first_sample + sample_index] & ADC_CODE_BITS_MASK) - mean_code);
        if (deviation > largest_deviation) largest_deviation = deviation;
    }
    /* one line per sample: code, K flag, then the bar */
    for (sample_index = 0; sample_index < number_of_samples; sample_index++) {
        uint16_t sample = recorded_samples[first_sample + sample_index];
        int code = sample & ADC_CODE_BITS_MASK;
        int star_column = half_width_chars + (int)lroundf((code - mean_code) / largest_deviation * half_width_chars);
        char line_text[8];
        snprintf(line_text, sizeof line_text, "%4d ", code);
        Serial.print(F("# "));
        Serial.print(line_text);
        Serial.print((sample & KNK_FLAG_BIT) ? 'K' : ' ');
        Serial.print(' ');
        /* draw up to the '*' or the '|', whichever is further right */
        for (column = 0; column <= max(star_column, half_width_chars); column++) {
            Serial.print(column == star_column ? '*' : (column == half_width_chars ? '|' : ' '));
        }
        Serial.println();
    }
}

#endif
