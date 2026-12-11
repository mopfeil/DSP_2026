/*
 * Sheet 5, Exercise 5.3 c, d -- Anti-aliasing filter before the ADC
 * (student template -- complete the parts marked TODO)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its table to the Serial Monitor.
 *
 * The "analog world" runs on a fine grid of 1 MHz. Every analog signal
 * goes through an analog anti-aliasing (AA) filter, simulated step by step
 * on this grid; an ADC with rate fs takes every (1 MHz / fs)-th filter
 * output. Test signals (the filters are linear, so each effect is measured
 * with its own signal):
 *   1. knock tones 6.5 kHz (1 V) + 10.5 kHz (0.5 V)       -> passband loss
 *   2. disturbance 0.5 V at f_d = fs - 6.5 kHz, e.g. injector interference;
 *      it aliases exactly onto 6.5 kHz
 *   3. white noise, sigma = 0.1 V, bandwidth 500 kHz  -> aliased noise in
 *      the knock band 5..11 kHz
 * Filters: none, RC (1st order), Butterworth 2nd and 4th order, cut-off
 * CUTOFF_FREQUENCY_HZ. All filters and both sampling rates run in ONE pass
 * over the fine grid: nothing of the 1 MHz signals is stored.
 * Filter states are float (the ESP32 FPU does float only, double runs in
 * software); its rounding (~1e-7) is far below the effects measured here.
 *
 * TODO map -- recommended order (c), (a), (b); until (c) is done all
 * amplitudes are 1e-12 (printed as -240 dB)
 *  (a) RC low-pass: decay factor in init_analog_lowpass(), update in
 *      rc_lowpass_step().
 *  (b) init_analog_lowpass(): 4th-order Butterworth = two 2nd-order sections.
 *  (c) add_to_tone_meter() and tone_meter_amplitude().
 *  Part d is a calculation with the printed table.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

#define FINE_GRID_RATE_HZ     1.0e6     /* "analog" time step 1 us             */
#define SETTLING_TIME_S       0.002     /* filter transients, not evaluated    */
#define MEASUREMENT_TIME_S    0.040     /* 260 periods of 6.5 kHz              */
#define CUTOFF_FREQUENCY_HZ   12000.0
#define NOISE_SIGMA_V         0.1
#define NUMBER_OF_ORDERS      4
#define NUMBER_OF_RATES       2

/* Types first: the Arduino builder puts function prototypes in front of
   the first function, and they must already know these types.          */
/* 2nd-order section, see design_biquad_section() */
struct BiquadSection {
    float a11, a12, a21, a22;           /* state matrix A */
    float b1, b2;                       /* input vector B */
    float position, velocity;           /* state (y, y') */
};

/* order 0 = no filter, 1 = RC, 2 = Butterworth (one section), 4 = two sections */
struct AnalogLowpass {
    int order;
    float rc_decay_per_step;            /* RC filter (order 1) */
    float rc_output;
    BiquadSection sections[2];          /* order 2: [0]; order 4: [0] then [1] */
};

/* correlation sums, see add_to_tone_meter() */
struct ToneMeter {
    double frequency_hz;                /* the tone to measure */
    double sum_cos;                     /* sum of x[n] cos(phase) */
    double sum_sin;                     /* sum of x[n] sin(phase) */
    int number_of_samples;
};

static const int filter_orders[NUMBER_OF_ORDERS] = {0, 1, 2, 4};
static const double sampling_rates_hz[NUMBER_OF_RATES] = {25000.0, 50000.0};

/* ---------------- random numbers for the white noise ---------------- */
/* xorshift32 as in Sheet 4: same numbers on every platform */
static unsigned int random_generator_state = 88172645u;

/* uniform in the open interval (0, 1) */
static double uniform_random_0_to_1(void)
{
    random_generator_state ^= random_generator_state << 13;
    random_generator_state ^= random_generator_state >> 17;
    random_generator_state ^= random_generator_state << 5;
    return ((random_generator_state >> 8) + 0.5) / 16777216.0;
}

/* Box-Muller: two uniform numbers -> one N(0, 1) number */
static double gaussian_random_std_normal(void)
{
    double uniform_for_radius = uniform_random_0_to_1();
    double uniform_for_angle = uniform_random_0_to_1();
    return sqrt(-2.0 * log(uniform_for_radius)) * cos(2.0 * M_PI * uniform_for_angle);
}

/* ---------------- analog filters --------------------------------------- */
/* 2nd-order section y'' + (w0/Q) y' + w0^2 y = w0^2 x (given).
   With x held constant over one step dt the exact update is linear:
     state(t+dt) = A state(t) + B x,   state = (y, y').
   A and B are found once by integrating the ODE over dt with RK4 in many
   small substeps (start in state (1,0), (0,1) -> columns of A; start at
   rest with x = 1 -> B). Same idea as the exact RC update in (a).        */

/* Moves the state (position = y, velocity = y') over the time dt with the
   input held constant; RK4 = four slope evaluations per substep. */
static void integrate_biquad_ode(double w0, double Q, double dt, double input, double *position, double *velocity)
{
    const int substeps = 100;
    double h = dt / substeps;           /* substep length */
    double p = *position;
    double v = *velocity;
    for (int step = 0; step < substeps; step++) {
        /* slopes (p', v') at the start, twice in the middle, at the end */
        double k1p = v;
        double k1v = w0 * w0 * (input - p) - w0 / Q * v;
        double k2p = v + 0.5 * h * k1v;
        double k2v = w0 * w0 * (input - (p + 0.5 * h * k1p)) - w0 / Q * (v + 0.5 * h * k1v);
        double k3p = v + 0.5 * h * k2v;
        double k3v = w0 * w0 * (input - (p + 0.5 * h * k2p)) - w0 / Q * (v + 0.5 * h * k2v);
        double k4p = v + h * k3v;
        double k4v = w0 * w0 * (input - (p + h * k3p)) - w0 / Q * (v + h * k3v);
        /* weighted mean of the four slopes */
        p += h / 6.0 * (k1p + 2 * k2p + 2 * k3p + k4p);
        v += h / 6.0 * (k1v + 2 * k2v + 2 * k3v + k4v);
    }
    *position = p;
    *velocity = v;
}

/* Computes A and B of one section (three runs of the ODE over dt) and
   resets its state. */
static void design_biquad_section(BiquadSection *section, double f0, double Q, double dt)
{
    double w0 = 2.0 * M_PI * f0;
    double p, v;

    /* start (1, 0), no input -> first column of A */
    p = 1.0;
    v = 0.0;
    integrate_biquad_ode(w0, Q, dt, 0.0, &p, &v);
    section->a11 = p;
    section->a21 = v;

    /* start (0, 1), no input -> second column of A */
    p = 0.0;
    v = 1.0;
    integrate_biquad_ode(w0, Q, dt, 0.0, &p, &v);
    section->a12 = p;
    section->a22 = v;

    /* start at rest, input 1 -> B */
    p = 0.0;
    v = 0.0;
    integrate_biquad_ode(w0, Q, dt, 1.0, &p, &v);
    section->b1 = p;
    section->b2 = v;

    /* filter at rest */
    section->position = 0.0f;
    section->velocity = 0.0f;
}

/* One step of dt: state = A state + B input; output y = position.
   new_position is kept apart because the velocity update still needs
   the old position. */
static float biquad_section_step(BiquadSection *section, float input)
{
    float new_position = section->a11 * section->position + section->a12 * section->velocity + section->b1 * input;
    section->velocity  = section->a21 * section->position + section->a22 * section->velocity + section->b2 * input;
    section->position  = new_position;
    return new_position;
}

/* Sets up one filter of the given order (all coefficients for dt = 1 us). */
static void init_analog_lowpass(AnalogLowpass *filter, int order)
{
    double dt = 1.0 / FINE_GRID_RATE_HZ;
    filter->order = order;
    filter->rc_output = 0.0f;
    /* TODO (a): y' = wc (x - y), wc = 2 pi fc. With x constant over one
       step dt the distance y - x shrinks by a fixed factor: solve the ODE
       over dt and store that factor.                                    */
    filter->rc_decay_per_step = 0.0f;   /* placeholder */
    /* Butterworth 2nd order: one section with Q = 1/sqrt(2) */
    if (order == 2) {
        design_biquad_section(&filter->sections[0], CUTOFF_FREQUENCY_HZ, 1.0 / sqrt(2.0), dt);
    }
    if (order == 4) {
        /* TODO (b): Butterworth order n = 4 = two sections, both with
           f0 = CUTOFF_FREQUENCY_HZ, Q_k = 1 / (2 sin((2k-1) pi / (2n))), k = 1, 2;
           design them like the 2nd-order case above. Check: -3.01 dB at fc. */
        filter->order = 0;              /* placeholder: no filter */
    }
}

/* (a) exact RC update for an input held constant over one step */
static float rc_lowpass_step(AnalogLowpass *filter, float input)
{
    /* TODO (a): new rc_output from the old one, the input and the decay
       factor (exact solution of the ODE over one step).
       Check: gain at 6.5 kHz -1.12 dB.                                  */
    (void)filter;
    return input;                       /* placeholder: no filter */
}

/* One 1-us step of the filter, whatever its order. */
static float analog_lowpass_step(AnalogLowpass *filter, float input)
{
    float first_section_output;
    switch (filter->order) {
    case 1:
        return rc_lowpass_step(filter, input);
    case 2:
        return biquad_section_step(&filter->sections[0], input);
    case 4:
        /* two sections in series */
        first_section_output = biquad_section_step(&filter->sections[0], input);
        return biquad_section_step(&filter->sections[1], first_section_output);
    default:
        return input;                   /* order 0: no filter */
    }
}

/* Theory: |H(f)| of a Butterworth filter of this order (RC = order 1) */
static double butterworth_magnitude(int order, double frequency_hz)
{
    return order == 0 ? 1.0 : 1.0 / sqrt(1.0 + pow(frequency_hz / CUTOFF_FREQUENCY_HZ, 2.0 * order));
}

/* ---------------- measurements on the SAMPLED signal ------------------- */
/* (c) Amplitude of the component at frequency_hz: correlate the ADC
   samples with cos and sin; for a whole number of periods A = 2 |sum| / N.
   ADC sample number sample_index is taken at the time sample_index / fs. */
static void add_to_tone_meter(ToneMeter *meter, double adc_sample, int sample_index,
                              double sampling_rate_hz)
{
    /* TODO (c): phase = 2 pi f n / fs; add adc_sample * cos(phase) and
       adc_sample * sin(phase) to the sums; count the sample.            */
    (void)adc_sample;
    (void)sample_index;
    (void)sampling_rate_hz;
    meter->number_of_samples++;
}

/* Amplitude of the measured tone from the correlation sums. */
static double tone_meter_amplitude(const ToneMeter *meter)
{
    /* TODO (c): A = 2 |sum| / N with |sum| = sqrt(sum_cos^2 + sum_sin^2).
       Check: order 0 gives 0.00 dB for both knock tones.               */
    (void)meter;
    return 1e-12;                       /* placeholder */
}

/* Mean noise PSD in f1..f2 (periodogram |X(f)|^2 / N every 25 Hz) relative
   to the PSD of the analog noise without filter and without aliasing
   (sigma^2 / fine-grid rate, two-sided). Phasor recursion in float.     */
static double band_noise_ratio(const float *adc_samples, int number_of_samples, double sampling_rate_hz,
                               double f1_hz, double f2_hz)
{
    double psd_sum = 0.0;
    int number_of_frequencies = 0;
    for (double frequency_hz = f1_hz; frequency_hz <= f2_hz + 1e-9; frequency_hz += 25.0) {
        /* DTFT at this frequency: X = sum x[n] e^(-j omega n) */
        double omega = 2.0 * M_PI * frequency_hz / sampling_rate_hz;
        /* e^(-j omega): the phasor is multiplied by it once per sample */
        float step_re = (float)cos(omega);
        float step_im = (float)-sin(omega);
        float phasor_re = 1.0f;         /* e^(-j omega n), starts at n = 0 */
        float phasor_im = 0.0f;
        float sum_re = 0.0f;
        float sum_im = 0.0f;
        for (int n = 0; n < number_of_samples; n++) {
            /* complex multiply: phasor *= step (new real part kept apart) */
            float next_phasor_re = phasor_re * step_re - phasor_im * step_im;
            sum_re += adc_samples[n] * phasor_re;
            sum_im += adc_samples[n] * phasor_im;
            phasor_im = phasor_re * step_im + phasor_im * step_re;
            phasor_re = next_phasor_re;
        }
        /* periodogram value |X|^2 / N */
        psd_sum += ((double)sum_re * sum_re + (double)sum_im * sum_im) / number_of_samples;
        number_of_frequencies++;
    }
    /* mean over the band, relative to the unfiltered analog noise PSD */
    return psd_sum / number_of_frequencies / (NOISE_SIGMA_V * NOISE_SIGMA_V * sampling_rate_hz / FINE_GRID_RATE_HZ);
}

/* ---------------- one pass over the fine grid -------------------------- */
/* the four test signals; each has its own set of filters */
enum { KNOCK_TONES, DISTURBANCE_25K, DISTURBANCE_50K, WHITE_NOISE, NUMBER_OF_SIGNALS };

static void run_all_measurements(void)
{
    /* static: these arrays would not fit on the 8 KB stack */
    static AnalogLowpass filters[NUMBER_OF_SIGNALS][NUMBER_OF_ORDERS];
    /* one tone meter per sampling rate and filter order */
    static ToneMeter knock_6k5[NUMBER_OF_RATES][NUMBER_OF_ORDERS];
    static ToneMeter knock_10k5[NUMBER_OF_RATES][NUMBER_OF_ORDERS];
    static ToneMeter disturbance_alias[NUMBER_OF_RATES][NUMBER_OF_ORDERS];
    /* the sampled noise is stored: its spectrum is evaluated at the end */
    float *noise_samples[NUMBER_OF_RATES][NUMBER_OF_ORDERS];
    int samples_per_measurement[NUMBER_OF_RATES];
    int decimation[NUMBER_OF_RATES];    /* fine-grid points per ADC sample */
    double disturbance_hz[NUMBER_OF_RATES];
    long settling_points = (long)(SETTLING_TIME_S * FINE_GRID_RATE_HZ);
    long total_points = settling_points + (long)(MEASUREMENT_TIME_S * FINE_GRID_RATE_HZ);
    int signal, order_index, rate_index;

    /* --- set up meters, noise buffers and filters --- */
    for (rate_index = 0; rate_index < NUMBER_OF_RATES; rate_index++) {
        decimation[rate_index] = (int)(FINE_GRID_RATE_HZ / sampling_rates_hz[rate_index] + 0.5);
        samples_per_measurement[rate_index] = (int)(MEASUREMENT_TIME_S * sampling_rates_hz[rate_index] + 0.5);
        disturbance_hz[rate_index] = sampling_rates_hz[rate_index] - 6500.0;   /* aliases onto 6.5 kHz */
        for (order_index = 0; order_index < NUMBER_OF_ORDERS; order_index++) {
            ToneMeter m6 = {6500.0, 0, 0, 0};
            ToneMeter m10 = {10500.0, 0, 0, 0};
            knock_6k5[rate_index][order_index] = m6;
            knock_10k5[rate_index][order_index] = m10;
            disturbance_alias[rate_index][order_index] = m6;
            /* 4 x (1000 + 2000) floats = 48 KB: heap, not the 8 KB stack */
            noise_samples[rate_index][order_index] = (float *)malloc(samples_per_measurement[rate_index] * sizeof(float));
            if (!noise_samples[rate_index][order_index]) {
                printf("out of memory\n");
                return;
            }
        }
    }
    for (signal = 0; signal < NUMBER_OF_SIGNALS; signal++) {
        for (order_index = 0; order_index < NUMBER_OF_ORDERS; order_index++) {
            init_analog_lowpass(&filters[signal][order_index], filter_orders[order_index]);
        }
    }

    /* --- the analog world, one 1-us step per pass --- */
    for (long fine_index = 0; fine_index < total_points; fine_index++) {
        double t = fine_index / FINE_GRID_RATE_HZ;
        float inputs[NUMBER_OF_SIGNALS];
        float outputs[NUMBER_OF_SIGNALS][NUMBER_OF_ORDERS];

        /* the four test signals at time t */
        inputs[KNOCK_TONES]     = (float)(sin(2 * M_PI * 6500.0 * t) + 0.5 * sin(2 * M_PI * 10500.0 * t + 1.0));
        inputs[DISTURBANCE_25K] = (float)(0.5 * sin(2 * M_PI * disturbance_hz[0] * t));
        inputs[DISTURBANCE_50K] = (float)(0.5 * sin(2 * M_PI * disturbance_hz[1] * t));
        inputs[WHITE_NOISE]     = (float)(NOISE_SIGMA_V * gaussian_random_std_normal());

        /* every signal through every filter */
        for (signal = 0; signal < NUMBER_OF_SIGNALS; signal++) {
            for (order_index = 0; order_index < NUMBER_OF_ORDERS; order_index++) {
                outputs[signal][order_index] = analog_lowpass_step(&filters[signal][order_index], inputs[signal]);
            }
        }

        /* the ADCs: only after the settling time, every decimation-th point */
        if (fine_index < settling_points) continue;
        for (rate_index = 0; rate_index < NUMBER_OF_RATES; rate_index++) {
            long offset = fine_index - settling_points;
            if (offset % decimation[rate_index] != 0) continue;     /* not an ADC instant */
            int sample_index = offset / decimation[rate_index];
            /* each rate has its own disturbance frequency */
            int disturbance_signal = rate_index == 0 ? DISTURBANCE_25K : DISTURBANCE_50K;
            for (order_index = 0; order_index < NUMBER_OF_ORDERS; order_index++) {
                /* feed the sample of every filter output to its meter */
                add_to_tone_meter(&knock_6k5[rate_index][order_index], outputs[KNOCK_TONES][order_index], sample_index, sampling_rates_hz[rate_index]);
                add_to_tone_meter(&knock_10k5[rate_index][order_index], outputs[KNOCK_TONES][order_index], sample_index, sampling_rates_hz[rate_index]);
                add_to_tone_meter(&disturbance_alias[rate_index][order_index], outputs[disturbance_signal][order_index], sample_index, sampling_rates_hz[rate_index]);
                noise_samples[rate_index][order_index][sample_index] = outputs[WHITE_NOISE][order_index];
            }
        }
    }

    /* --- result table, one block per sampling rate --- */
    printf("AA filter cut-off fc = %.0f Hz, analog grid %.0f MHz, measurement %.0f ms after %.0f ms settling\n",
           CUTOFF_FREQUENCY_HZ, FINE_GRID_RATE_HZ / 1e6, MEASUREMENT_TIME_S * 1e3, SETTLING_TIME_S * 1e3);
    for (rate_index = 0; rate_index < NUMBER_OF_RATES; rate_index++) {
        double fs = sampling_rates_hz[rate_index];
        printf("\nfs = %.0f Hz: disturbance at f_d = %.0f Hz aliases onto 6.5 kHz;"
               " first frequency folding into 0..10.5 kHz: %.1f kHz\n",
               fs, disturbance_hz[rate_index], (fs - 10500.0) / 1e3);
        printf("  order | gain 6.5k  gain 10.5k | alias of f_d (A_out/A_in) | "
               "theory |H(f_d)| | noise PSD 5-11 kHz\n");
        for (order_index = 0; order_index < NUMBER_OF_ORDERS; order_index++) {
            /* measured amplitude / input amplitude */
            double gain_6k5 = tone_meter_amplitude(&knock_6k5[rate_index][order_index]) / 1.0;
            double gain_10k5 = tone_meter_amplitude(&knock_10k5[rate_index][order_index]) / 0.5;
            double alias_gain = tone_meter_amplitude(&disturbance_alias[rate_index][order_index]) / 0.5;
            double noise_ratio = band_noise_ratio(noise_samples[rate_index][order_index], samples_per_measurement[rate_index],
                                                  fs, 5000.0, 11000.0);
            printf("    %d   | %6.2f dB  %6.2f dB  |   %7.4f  = %6.1f dB     | %6.1f dB   |  %+5.1f dB\n",
                   filter_orders[order_index], 20 * log10(gain_6k5), 20 * log10(gain_10k5), alias_gain,
                   20 * log10(alias_gain), 20 * log10(butterworth_magnitude(filter_orders[order_index], disturbance_hz[rate_index])),
                   10 * log10(noise_ratio));
            free(noise_samples[rate_index][order_index]);   /* no longer needed */
        }
    }
}

void setup()
{
    Serial.begin(115200);
    delay(100);              /* let the UART settle, first lines not lost */
    run_all_measurements();
    printf("\ndone.\n");
}

void loop() {}
