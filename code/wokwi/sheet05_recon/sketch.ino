/*
 * Sheet 5, Exercise 5.3 a, b -- Reconstruction: zero-order hold, linear
 * and (Hann-tapered) sinc interpolation
 * (student template -- complete the parts marked TODO)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints tables and ASCII plots (asciiplot.h) to the Serial
 * Monitor.
 *
 * A sine is sampled at fs = 25 kHz. Its "continuous" version lives on a
 * fine grid with FINE_POINTS_PER_SAMPLE points per sampling interval
 * (1 MHz); there it is compared with the reconstruction from the samples:
 *   NMSE = sum e^2 / sum x^2   over the central part of the record.
 * The fine grid is never stored (24000 points): every value is computed
 * where it is needed, only the 600 samples are kept.
 *
 * TODO map -- recommended order (a1), (a2), (a3); until then the methods
 * return 0 and their NMSE is 0 dB.
 *  (a1) reconstruct_zero_order_hold()
 *  (a2) reconstruct_linear()
 *  (a3) interpolation_kernel(): sinc, optionally with the Hann taper.
 *  Part b needs no extra code.
 */
#include <stdio.h>
#include <math.h>
#include "asciiplot.h"

#define SAMPLING_RATE_HZ        25000.0
#define FINE_POINTS_PER_SAMPLE  40
#define NUMBER_OF_SAMPLES       600     /* 24 ms */
#define FINE_GRID_LENGTH        (NUMBER_OF_SAMPLES * FINE_POINTS_PER_SAMPLE)
#define SINC_HALF_LENGTH        16      /* K: terms k = n-K .. n+K+1 */
#define KERNEL_TERMS            (2 * SINC_HALF_LENGTH + 2)
/* the sums near the record ends lack terms: evaluate only the middle */
#define FIRST_EVALUATED_POINT   (2 * SINC_HALF_LENGTH * FINE_POINTS_PER_SAMPLE)
#define END_OF_EVALUATED_POINTS (FINE_GRID_LENGTH - FIRST_EVALUATED_POINT)

/* the reconstruction methods; NUMBER_OF_METHODS counts them */
enum { ZERO_ORDER_HOLD, LINEAR, PLAIN_SINC, HANN_SINC, NUMBER_OF_METHODS };

static float samples[NUMBER_OF_SAMPLES];    /* x[n] of the current test sine */
/* kernel value for every fine-grid position inside an interval and every
   term of the sum: computing sin/cos per term would make the program
   ~30 times slower (double runs in software on the ESP32)             */
static float kernel_table[2][FINE_POINTS_PER_SAMPLE][KERNEL_TERMS];

/* sinc(u) = sin(pi u) / (pi u), with the limit 1 at u = 0 */
static double sinc(double u)
{
    return fabs(u) < 1e-12 ? 1.0 : sin(M_PI * u) / (M_PI * u);
}

/* the "continuous" test signal at fine-grid point fine_index */
static double original_signal(double frequency_hz, int fine_index)
{
    return sin(2.0 * M_PI * frequency_hz * fine_index / (FINE_POINTS_PER_SAMPLE * SAMPLING_RATE_HZ) + 0.7);
}

/* (a1) x_r = x[n] during the whole interval n. */
static double reconstruct_zero_order_hold(int fine_index)
{
    /* TODO (a1): sample n = fine_index / FINE_POINTS_PER_SAMPLE (integer
       division) is held. Check: 1000 Hz -> about -17 dB.               */
    (void)fine_index;
    return 0.0;                         /* placeholder */
}

/* (a2) Straight line from x[n] to x[n+1]; the last sample is held. */
static double reconstruct_linear(int fine_index)
{
    /* TODO (a2): n as in (a1), fraction u = (fine_index % FINE_POINTS_PER_SAMPLE)
       / FINE_POINTS_PER_SAMPLE in [0, 1) (as double!); result
       (1 - u) x[n] + u x[n+1]; for the last sample return x[n].
       Check: 1000 Hz -> about -45 dB.                                  */
    (void)fine_index;
    return 0.0;                         /* placeholder */
}

/* (a3) Weight of a sample that lies u sampling periods away. The Hann
   taper w(u) = 1/2 + 1/2 cos(pi u / (K+1)) brings the truncated sinc
   smoothly to 0 at |u| = K+1.                                          */
static double interpolation_kernel(double u, bool use_hann_taper)
{
    /* TODO (a3): plain: sinc(u). Tapered: 0 for |u| >= K+1, otherwise
       sinc(u) * w(u). The table and the sum are done by the given code.
       Check (1000 Hz): plain about -45 dB, tapered about -99 dB.        */
    (void)u;
    (void)use_hann_taper;
    (void)sinc;
    return 0.0;                         /* placeholder */
}

/* Term k = n - K + term of the sum lies u = fraction - (k - n) away. */
static void build_kernel_tables(void)
{
    int taper, position, term;
    for (taper = 0; taper < 2; taper++) {                               /* plain, Hann */
        for (position = 0; position < FINE_POINTS_PER_SAMPLE; position++) {   /* inside the interval */
            for (term = 0; term < KERNEL_TERMS; term++) {               /* k = n-K .. n+K+1 */
                double u = (double)position / FINE_POINTS_PER_SAMPLE - (term - SINC_HALF_LENGTH);
                kernel_table[taper][position][term] = (float)interpolation_kernel(u, taper == 1);
            }
        }
    }
}

/* x_r(t) = sum_k x[k] kernel(t/T - k); float sum, the FPU does float only */
static double reconstruct_sinc(int fine_index, bool use_hann_taper)
{
    int sample_index = fine_index / FINE_POINTS_PER_SAMPLE;
    int term;
    /* the precomputed weights for this position inside the interval */
    const float *kernel = kernel_table[use_hann_taper][fine_index % FINE_POINTS_PER_SAMPLE];
    float sum = 0.0f;
    for (term = 0; term < KERNEL_TERMS; term++) {
        int k = sample_index - SINC_HALF_LENGTH + term;
        /* samples outside the record count as 0 */
        if (k >= 0 && k < NUMBER_OF_SAMPLES) sum += samples[k] * kernel[term];
    }
    return sum;
}

/* value of method "method" at fine-grid point fine_index */
static double reconstruct(int method, int fine_index)
{
    switch (method) {
    case ZERO_ORDER_HOLD: return reconstruct_zero_order_hold(fine_index);
    case LINEAR:          return reconstruct_linear(fine_index);
    case PLAIN_SINC:      return reconstruct_sinc(fine_index, false);
    default:              return reconstruct_sinc(fine_index, true);
    }
}

/* the ADC: every FINE_POINTS_PER_SAMPLE-th point of the fine grid */
static void sample_sine(double frequency_hz)
{
    int sample_index;
    for (sample_index = 0; sample_index < NUMBER_OF_SAMPLES; sample_index++) {
        samples[sample_index] = (float)original_signal(frequency_hz, sample_index * FINE_POINTS_PER_SAMPLE);
    }
}

/* one pass over the fine grid for all methods: the sine is computed once */
static void measure_nmse_db(double frequency_hz, double nmse_db[NUMBER_OF_METHODS])
{
    double error_energy[NUMBER_OF_METHODS] = {0};
    double signal_energy = 0.0;
    int fine_index, method;
    sample_sine(frequency_hz);
    for (fine_index = FIRST_EVALUATED_POINT; fine_index < END_OF_EVALUATED_POINTS; fine_index++) {
        /* original value once, then the error of every method */
        double original = original_signal(frequency_hz, fine_index);
        signal_energy += original * original;
        for (method = 0; method < NUMBER_OF_METHODS; method++) {
            double error = reconstruct(method, fine_index) - original;
            error_energy[method] += error * error;
        }
    }
    /* normalised error energy in dB */
    for (method = 0; method < NUMBER_OF_METHODS; method++) {
        nmse_db[method] = 10.0 * log10(error_energy[method] / signal_energy);
    }
}

/* 10 sampling intervals from sample 400 on: original and reconstruction
   (the 8 kHz sine must already be sampled) */
static void plot_reconstruction(int method, const char *title)
{
    static double original_curve[10 * FINE_POINTS_PER_SAMPLE];
    static double reconstructed_curve[10 * FINE_POINTS_PER_SAMPLE];
    int point;
    int first_point = 400 * FINE_POINTS_PER_SAMPLE;
    for (point = 0; point < 10 * FINE_POINTS_PER_SAMPLE; point++) {
        original_curve[point] = original_signal(8000.0, first_point + point);
        reconstructed_curve[point] = reconstruct(method, first_point + point);
    }
    ap_plot2(original_curve, reconstructed_curve, 10 * FINE_POINTS_PER_SAMPLE, title);
}

/* b) Reconstruct a 15 kHz tone; compare with the original and with the
   10 kHz alias; frequency from the zero crossings of the reconstruction. */
static void reconstruct_tone_above_nyquist(void)
{
    double error_to_original = 0.0;
    double error_to_alias = 0.0;
    double original_energy = 0.0;
    double alias_energy = 0.0;
    double previous = 0.0;              /* reconstruction at the previous point */
    int fine_index;
    int zero_crossings = 0;
    int first_crossing = -1;
    int last_crossing = -1;
    sample_sine(15000.0);
    for (fine_index = FIRST_EVALUATED_POINT; fine_index < END_OF_EVALUATED_POINTS; fine_index++) {
        double reconstructed = reconstruct(HANN_SINC, fine_index);
        double original = original_signal(15000.0, fine_index);
        /* sin(2 pi 15 kHz n/fs + 0.7) = sin(2 pi (15 - 25) kHz n/fs + 0.7) */
        double alias = original_signal(-10000.0, fine_index);
        /* error energies against both candidates */
        error_to_original += (reconstructed - original) * (reconstructed - original);
        error_to_alias += (reconstructed - alias) * (reconstructed - alias);
        original_energy += original * original;
        alias_energy += alias * alias;
        /* sign change = zero crossing */
        if (fine_index > FIRST_EVALUATED_POINT && (previous < 0.0) != (reconstructed < 0.0)) {
            if (first_crossing < 0) first_crossing = fine_index;
            last_crossing = fine_index;
            zero_crossings++;
        }
        previous = reconstructed;
    }
    /* frequency = (crossings - 1) / 2 periods per time between first and last */
    printf("\nb) 15 kHz tone sampled at %.0f Hz and sinc-reconstructed:\n", SAMPLING_RATE_HZ);
    printf("   NMSE = %.2f dB, zero-crossing frequency of the original %.0f Hz,"
           " of the reconstruction %.0f Hz\n", 10.0 * log10(error_to_original / original_energy), 15000.0,
           zero_crossings < 2 ? 0.0 :
           (zero_crossings - 1) / 2.0 / ((double)(last_crossing - first_crossing) / (FINE_POINTS_PER_SAMPLE * SAMPLING_RATE_HZ)));
    printf("   NMSE against the alias sin(-2 pi 10 kHz t + 0.7): %.2f dB\n",
           10.0 * log10(error_to_alias / alias_energy));
}

static void run_all_measurements(void)
{
    static const double test_frequencies_hz[] = {500, 1000, 2500, 5000, 8000, 10500, 12000};
    double nmse_db[NUMBER_OF_METHODS];
    int table_index;

    build_kernel_tables();

    /* a) table: NMSE of every method for every test frequency */
    printf("a) fs = %.0f Hz, fine grid %d x oversampled, sinc kernel +-%d samples\n",
           SAMPLING_RATE_HZ, FINE_POINTS_PER_SAMPLE, SINC_HALF_LENGTH);
    printf("   f [Hz]   f/fs    ZOH     ZOH theory   LIN      SINC     WSINC   (NMSE in dB)\n");
    for (table_index = 0; table_index < 7; table_index++) {
        double frequency_hz = test_frequencies_hz[table_index];
        double omega_times_ts = 2.0 * M_PI * frequency_hz / SAMPLING_RATE_HZ;   /* for the ZOH theory */
        measure_nmse_db(frequency_hz, nmse_db);
        printf("  %6.0f   %5.3f  %7.2f  %7.2f    %7.2f  %7.2f  %7.2f\n", frequency_hz,
               frequency_hz / SAMPLING_RATE_HZ, nmse_db[ZERO_ORDER_HOLD],
               10.0 * log10(2.0 * (1.0 - sin(omega_times_ts) / omega_times_ts)),
               nmse_db[LINEAR], nmse_db[PLAIN_SINC], nmse_db[HANN_SINC]);
    }

    /* a) plots: 8 kHz sine, 0.4 ms = 10 samples */
    sample_sine(8000.0);
    plot_reconstruction(ZERO_ORDER_HOLD, "8 kHz, fs = 25 kHz, 0.4 ms: original (*) and ZOH (o)");
    plot_reconstruction(LINEAR, "8 kHz: original (*) and linear interpolation (o)");
    plot_reconstruction(HANN_SINC, "8 kHz: original (*) and windowed-sinc reconstruction (o)");

    reconstruct_tone_above_nyquist();
}

void setup()
{
    Serial.begin(115200);
    delay(100);              /* let the UART settle, first lines not lost */
    run_all_measurements();
    printf("\ndone.\n");
}

void loop() {}
