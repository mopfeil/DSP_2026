/*
 * Sheet 4, Exercise 4.3 -- Quantisation noise and sampling jitter
 * (REFERENCE SOLUTION)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints tables and ASCII plots (asciiplot.h) to the Serial
 * Monitor. Every measurement compares ideal samples with the same samples
 * after one imperfection (quantiser, timing jitter); the difference is the
 * error. The ESP32 has an FPU for float only, double runs in software, so
 * the run takes a while.
 *
 * ESP32 memory: ~300 KB heap, but only 8 KB stack for the Arduino task --
 * the sample arrays are float and come from malloc(). float rounding
 * (~1e-7) is far below the smallest measured error (16 bit: ~1e-5); all
 * sums and sine arguments are computed in double.
 *
 * Solution map
 *  (a) quantise_ideal_adc(): round to the nearest step with
 *      floor(x/step + 0.5), clip to the 2^N codes;
 *      measure_snr_db(): 10 log10(sum x^2 / sum e^2).
 *  (c) measure_snr_of_jittered_sampling(): the sine evaluated at
 *      t + jitter_std_s * gaussian_random_std_normal().
 *  Parts b and d use the same functions (amplitude 0.1, 12 bits).
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "asciiplot.h"

/* x.0: n / SAMPLING_RATE_HZ must be a floating-point division.
   The test frequency is not commensurate with the sampling rate, otherwise
   the error repeats periodically and is not "noise" (see Ex. 4.2 d).    */
#define SAMPLING_RATE_HZ        50000.0
#define SAMPLES_PER_MEASUREMENT 10000
#define TEST_FREQUENCY_HZ       1234.5

/* Own xorshift32 generator instead of rand(): rand() differs between C
   libraries, a fixed seed gives the same table in Wokwi and on any PC.
   The seed must not be 0 (0 would stay 0 forever).                     */
static unsigned int random_generator_state = 2463534242u;

/* Uniform in the OPEN interval (0, 1): never 0, log(0) in the Gaussian! */
static double uniform_random_0_to_1(void)
{
    /* Marsaglia's shifts 13, 17, 5: period 2^32 - 1; then the top 24 bits
       + 0.5, divided by 2^24                                             */
    random_generator_state ^= random_generator_state << 13;
    random_generator_state ^= random_generator_state >> 17;
    random_generator_state ^= random_generator_state << 5;
    return ((random_generator_state >> 8) + 0.5) / 16777216.0;
}

/* Box-Muller: two uniform numbers -> one N(0, 1) number. */
static double gaussian_random_std_normal(void)
{
    double uniform_for_radius = uniform_random_0_to_1();   /* sets the size */
    double uniform_for_angle = uniform_random_0_to_1();    /* sets the sign */
    return sqrt(-2.0 * log(uniform_for_radius)) * cos(2.0 * M_PI * uniform_for_angle);
}

/* (a) Ideal mid-tread N-bit ADC (+ ideal DAC) for the full-scale range
   [-1, 1): returns code * step, so the result has the units of the input
   and result - input is the quantisation error.                        */
static double quantise_ideal_adc(double input_value, int number_of_bits)
{
    /* 2^N codes share the range 2 -> step = 2 / 2^N (1 LSB) */
    double quantisation_step = 2.0 / (double)(1L << number_of_bits);

    /* nearest code; floor(.. + 0.5) rounds correctly also for negative inputs; a cast
       would truncate towards zero                                       */
    long adc_code = (long)floor(input_value / quantisation_step + 0.5);

    /* clip to the code range of a two's complement N-bit ADC */
    long largest_adc_code = (1L << (number_of_bits - 1)) - 1;
    long smallest_adc_code = -(1L << (number_of_bits - 1));
    if (adc_code > largest_adc_code) adc_code = largest_adc_code;
    if (adc_code < smallest_adc_code) adc_code = smallest_adc_code;

    return adc_code * quantisation_step;    /* code back to input units */
}

/* SNR = 10 log10(signal power / error power); both sums have the same
   number of terms, so the 1/n of the means cancels.                    */
static double measure_snr_db(const float *ideal_samples, const float *distorted_samples, int number_of_samples)
{
    /* double sums: a float sum of 10^4 terms would lose several digits */
    double sum_of_squared_signal = 0.0;
    double sum_of_squared_error = 0.0;
    int sample_index;
    for (sample_index = 0; sample_index < number_of_samples; sample_index++) {
        /* error = what the imperfection added to the ideal sample */
        double sample_error = (double)distorted_samples[sample_index] - ideal_samples[sample_index];
        sum_of_squared_signal += (double)ideal_samples[sample_index] * ideal_samples[sample_index];
        sum_of_squared_error += sample_error * sample_error;
    }
    /* power ratio -> dB */
    return 10.0 * log10(sum_of_squared_signal / sum_of_squared_error);
}

/* float on the heap (malloc in run_all_measurements()): 2 x 40 KB do not
   fit on the 8 KB stack; float halves the RAM need compared with double. */
static float *ideal_samples, *distorted_samples;

/* (a), (b) Fills both arrays (ideal sine, quantised sine) and returns
   their SNR. The phase 0.3 avoids starting exactly on a code boundary. */
static double measure_snr_of_quantised_sine(double sine_amplitude, int number_of_bits)
{
    int sample_index;
    for (sample_index = 0; sample_index < SAMPLES_PER_MEASUREMENT; sample_index++) {
        /* ideal sample at t = n / fs */
        ideal_samples[sample_index] = (float)(sine_amplitude * sin(2.0 * M_PI * TEST_FREQUENCY_HZ * sample_index / SAMPLING_RATE_HZ + 0.3));
        /* quantise the STORED float, so the two arrays differ only by
           the quantisation and not by the float rounding               */
        distorted_samples[sample_index] = (float)quantise_ideal_adc(ideal_samples[sample_index], number_of_bits);
    }
    return measure_snr_db(ideal_samples, distorted_samples, SAMPLES_PER_MEASUREMENT);
}

/* (c) The reference is the sine at the ideal instant n / fs, the ADC gets
   it at a slightly wrong instant (new random timing error per sample).
   number_of_bits > 0 (part d): the jittered value is also quantised.    */
static double measure_snr_of_jittered_sampling(double sine_frequency_hz, double jitter_std_s, int number_of_bits)
{
    double sine_amplitude = 0.999;          /* just below full scale */
    double sample_seen_by_adc;
    int sample_index;
    for (sample_index = 0; sample_index < SAMPLES_PER_MEASUREMENT; sample_index++) {
        /* reference: the sine at the ideal instant */
        double ideal_sampling_instant_s = sample_index / SAMPLING_RATE_HZ;
        ideal_samples[sample_index] = (float)(sine_amplitude * sin(2.0 * M_PI * sine_frequency_hz * ideal_sampling_instant_s + 0.3));
        /* solution (c): the same sine at the jittered instant */
        sample_seen_by_adc = sine_amplitude * sin(2.0 * M_PI * sine_frequency_hz
                             * (ideal_sampling_instant_s + jitter_std_s * gaussian_random_std_normal()) + 0.3);
        /* (d) optionally also quantised */
        if (number_of_bits > 0) {
            sample_seen_by_adc = quantise_ideal_adc(sample_seen_by_adc, number_of_bits);
        }
        distorted_samples[sample_index] = (float)sample_seen_by_adc;
    }
    return measure_snr_db(ideal_samples, distorted_samples, SAMPLES_PER_MEASUREMENT);
}

/* "static" locals live in static memory, not on the small stack. */
static void run_all_measurements(void)
{
    static double snr_deviation_from_rule_db[13];
    static const double test_frequencies_hz[] = {100, 1000, 3000, 6500, 10500, 20000};
    static const double jitter_std_values_s[] = {0.1e-6, 1e-6, 4e-6};
    int table_index, jitter_index;

    /* (float *) cast: a .ino file is compiled as C++ */
    ideal_samples = (float *)malloc(SAMPLES_PER_MEASUREMENT * sizeof(float));
    distorted_samples = (float *)malloc(SAMPLES_PER_MEASUREMENT * sizeof(float));
    if (!ideal_samples || !distorted_samples) {
        printf("out of memory\n");
        return;
    }

    /* ---------------- a) + b) quantisation ---------------- */
    /* per N: full scale and -20 dBFS (signal power / 100) next to the rule */
    printf("a/b) quantised sine, f0 = %.1f Hz, fs = %.0f Hz, %d samples\n",
           TEST_FREQUENCY_HZ, SAMPLING_RATE_HZ, SAMPLES_PER_MEASUREMENT);
    printf("  N   SNR(full scale)  6.02N+1.76   SNR(-20 dBFS)  expected\n");
    for (table_index = 0; table_index < 13; table_index++) {     /* N = 4 .. 16 */
        int number_of_bits = 4 + table_index;
        double quantisation_step = 2.0 / (double)(1L << number_of_bits);
        /* the largest code is +1 - step: amplitude 1 - step/2 reaches it
           without clipping                                              */
        double measured_snr_full_scale_db = measure_snr_of_quantised_sine(1.0 - quantisation_step / 2, number_of_bits);
        double measured_snr_minus_20_dbfs_db = measure_snr_of_quantised_sine(0.1, number_of_bits);
        double predicted_snr_db = 6.02 * number_of_bits + 1.76;
        snr_deviation_from_rule_db[table_index] = measured_snr_full_scale_db - predicted_snr_db;
        printf(" %2d   %8.2f dB     %8.2f dB    %8.2f dB   %8.2f dB\n",
               number_of_bits, measured_snr_full_scale_db, predicted_snr_db, measured_snr_minus_20_dbfs_db, predicted_snr_db - 20.0);
    }
    /* plot the deviation from the rule (large for small N) */
    ap_size(52, 12);
    ap_stem(snr_deviation_from_rule_db, 13, "SNR(measured) - (6.02N+1.76) [dB] for N = 4..16");
    ap_size(72, 20);                            /* back to the default */

    /* ---------------- c) jitter alone ---------------- */
    printf("\nc) ideal sampling with Gaussian timing jitter\n");
    printf("  f [Hz]   sigma_j [us]   SNR meas [dB]   -20log10(2 pi f sj) [dB]\n");
    for (jitter_index = 0; jitter_index < 3; jitter_index++) {
        for (table_index = 0; table_index < 6; table_index++) {
            /* number_of_bits = 0: no quantiser, the error is jitter only */
            double measured_snr_db = measure_snr_of_jittered_sampling(test_frequencies_hz[table_index], jitter_std_values_s[jitter_index], 0);
            /* rule: slope of the sine (2 pi f A) times sigma_j */
            double predicted_snr_db = -20.0 * log10(2.0 * M_PI * test_frequencies_hz[table_index] * jitter_std_values_s[jitter_index]);
            printf("  %7.0f   %6.1f        %8.2f        %8.2f\n",
                   test_frequencies_hz[table_index], jitter_std_values_s[jitter_index] * 1e6, measured_snr_db, predicted_snr_db);
        }
    }

    /* ---------------- d) 12-bit ADC + jitter: ENOB ---------------- */
    /* ENOB = N of an ideal ADC with the same SNR (the rule solved for N) */
    printf("\nd) 12-bit quantiser plus jitter: SNR and ENOB = (SNR-1.76)/6.02\n");
    printf("  f [Hz]   sigma_j [us]   SNR [dB]   ENOB [bit]\n");
    for (jitter_index = 0; jitter_index < 3; jitter_index++) {
        /* frequency table entries 0, 1, 3, 5 */
        for (table_index = 0; table_index < 6; table_index += (table_index == 0 ? 1 : 2)) {
            /* 12 bits: quantisation and jitter noise add up */
            double measured_snr_db = measure_snr_of_jittered_sampling(test_frequencies_hz[table_index], jitter_std_values_s[jitter_index], 12);
            printf("  %7.0f   %6.1f      %7.2f     %5.2f\n",
                   test_frequencies_hz[table_index], jitter_std_values_s[jitter_index] * 1e6, measured_snr_db, (measured_snr_db - 1.76) / 6.02);
        }
    }
    /* equal noise: -20 log10(2 pi f sj) = 6.02*12 + 1.76, solved for f */
    printf("  frequency where jitter noise = 12-bit quantisation noise, "
           "sigma_j = 1 us: %.1f Hz\n",
           pow(10.0, -(6.02 * 12 + 1.76) / 20.0) / (2.0 * M_PI * 1e-6));
    /* a rerun would leak 80 KB */
    free(ideal_samples);
    free(distorted_samples);
}

/* The program runs ONCE in setup(); printf also goes to the Serial Monitor. */
void setup()
{
    Serial.begin(115200);
    delay(100);              /* let the UART settle, first lines not lost */
    run_all_measurements();
    printf("\ndone.\n");
}

void loop() {}
