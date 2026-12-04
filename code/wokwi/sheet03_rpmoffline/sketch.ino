/*
 * Sheet 3, Exercise 3.3 a) + d) -- smoothing the per-tooth engine speed,
 * offline prediction (student template)
 *
 * ESP32 as a plain C computer (no circuit): runs once in setup() and prints
 * results and ASCII plots to the Serial Monitor. Same processing as the
 * real-time sketch sheet03_rpmfilter, but the TRUE speed of the simulated
 * engine is known, so every filter can be compared with it in numbers.
 * Crank edges are time-stamped on a 0.5 us grid (Timer1 of the Uno, Ex. 1.3).
 * Printed blocks: (b) const, (c) step, (d) ramp = Ex. 3.3 a); (e) = Ex. 3.3 d).
 *
 * TODO map (the program runs before; it then prints zeros / raw data)
 *  (a) simulate_per_tooth_speed(): per-tooth speed from the period, gap handling.
 *  (b) moving_average(), exp_smoother() -> blocks (b)-(d) become meaningful.
 *  (e) segment_speed(), predict() -> design table (e).
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "engine_signals.h"
#include "asciiplot.h"

#define TIMER_TICK_SECONDS          0.5e-6
#define MAX_SPEED_SAMPLES           6000
#define GAP_MODE_NAIVE              0  /* gap period used like a tooth period */
#define GAP_MODE_ONE_SAMPLE_X3      1
#define GAP_MODE_THREE_SAMPLES_X3   2  /* one sample per 6 deg again          */

/* ~100 KB together: too much for the static RAM segment of the ESP32, so
   they are malloc'ed in run_all_scenarios(). The two filter outputs are
   scratch buffers, reused for different filters.                          */
static float  *raw_speed_rpm, *true_speed_rpm, *filter_output_a_rpm, *filter_output_b_rpm;
static char   *sample_is_from_gap;

/* The "driver"; the engine model adds the +-1 % 2nd-order ripple itself. */
static double true_speed_profile_rpm(int scenario, double time_s)
{
    switch (scenario) {
    case 1:  return time_s < 0.505 ? 3000.0 : 5000.0;
    case 2:  if (time_s < 0.2) return 2000.0;
             if (time_s < 1.2) return 2000.0 + 3000.0 * (time_s - 0.2);
             return 5000.0;
    case 3:  if (time_s < 0.2) return 400.0;
             return 400.0 + 5000.0 * (time_s - 0.2);
    default: return 3000.0;
    }
}

/* Edges must be exact in TIME: the engine moves in 10 us steps, an edge
   inside a step is interpolated linearly and floored to the timer grid
   (like reading TCNT1). The rest mirrors ISR + loop() of the real-time
   sketch. Returns the number of samples.                                  */
static int simulate_per_tooth_speed(int scenario, double end_time_s, int gap_mode)
{
    es_engine_t engine;
    double step_s = 1e-5, crank_angle_before_step_deg, time_before_step_s;
    long edge_time_ticks, previous_edge_time_ticks = -1,
         tooth_period_ticks, previous_tooth_period_ticks = 0;
    int number_of_samples = 0, synced_to_gap = 0;
    es_init(&engine, true_speed_profile_rpm(scenario, 0.0), 99u);
    while (engine.t < end_time_s
           && number_of_samples < MAX_SPEED_SAMPLES - 3) {  /* room for 3 gap samples */
        double step_start_angle_deg, step_end_angle_deg, next_edge_angle_deg;
        int next_tooth_number;
        engine.rpm = true_speed_profile_rpm(scenario, engine.t);
        crank_angle_before_step_deg = engine.theta; time_before_step_s = engine.t;
        es_advance(&engine, step_s);
        /* theta wraps at 720 deg: undo the wrap so that end >= start */
        step_start_angle_deg = fmod(crank_angle_before_step_deg, 360.0);
        step_end_angle_deg = step_start_angle_deg + (engine.theta - crank_angle_before_step_deg);
        if (step_end_angle_deg < step_start_angle_deg) step_end_angle_deg += 720.0;
        next_tooth_number = (int)floor(step_start_angle_deg / 6.0) + 1;
        next_edge_angle_deg = 6.0 * next_tooth_number;
        /* teeth 58, 59 are missing */
        if (next_edge_angle_deg > step_end_angle_deg || (next_tooth_number % 60) >= 58)
            continue;
        edge_time_ticks = (long)floor((time_before_step_s
                                       + step_s * (next_edge_angle_deg - step_start_angle_deg)
                                         / (step_end_angle_deg - step_start_angle_deg))
                                      / TIMER_TICK_SECONDS);
        if (previous_edge_time_ticks >= 0) {
            int is_gap, repetitions = 1, i;
            double speed_rpm;
            tooth_period_ticks = edge_time_ticks - previous_edge_time_ticks;
            is_gap = previous_tooth_period_ticks > 0  /* same gap test as the ISR */
                     && tooth_period_ticks > 2 * previous_tooth_period_ticks;
            previous_tooth_period_ticks = tooth_period_ticks;
            if (is_gap) synced_to_gap = 1;
            if (synced_to_gap) {
                /* ---- (a) per-tooth speed, gap handling ---------------- */
                /* TODO (a): speed_rpm from tooth_period_ticks (6 deg = 1/60 rev,
                   so rpm = 1 / T[s], Ex. 2.1 c). The gap spans 3 teeth:
                     GAP_MODE_NAIVE:            speed_rpm unchanged
                     GAP_MODE_ONE_SAMPLE_X3:    corrected speed, one sample
                     GAP_MODE_THREE_SAMPLES_X3: corrected speed, repetitions = 3
                   Check: (b) const, gap x3: raw mean close to 3000 rpm.       */
                speed_rpm = 0.0;           /* placeholder */
                (void)gap_mode;
                for (i = 0; i < repetitions; i++) {
                    raw_speed_rpm[number_of_samples] = speed_rpm;
                    true_speed_rpm[number_of_samples] = engine.rpm;
                    sample_is_from_gap[number_of_samples] = is_gap;
                    number_of_samples++;
                }
            }
        }
        previous_edge_time_ticks = edge_time_ticks;
    }
    return number_of_samples;
}

/* ---- (b) filters ------------------------------------------------------ */
/* Both are pre-loaded with the first input, as if the engine had always run
   at that speed: no start-up from 0 rpm that would spoil the statistics. */
static void moving_average(const float *input_rpm, int number_of_samples,
                           int window_length, float *output_rpm)
{
    int k;
    (void)window_length;
    /* TODO (b): running sum (a double: no rounding drift), started with
       window_length * input_rpm[0]; per k add the newest, subtract the
       oldest sample (input_rpm[0] while k < window_length).
       Check: (b) const, gap x3: MA30 has a much smaller std than raw.     */
    for (k = 0; k < number_of_samples; k++) output_rpm[k] = input_rpm[k];  /* placeholder */
}

static void exp_smoother(const float *input_rpm, int number_of_samples,
                         double alpha, float *output_rpm)
{
    int k;
    (void)alpha;
    /* TODO (b): y[k] = y[k-1] + alpha (x[k] - y[k-1]); state in a local
       double, started with input_rpm[0].                                  */
    for (k = 0; k < number_of_samples; k++) output_rpm[k] = input_rpm[k];  /* placeholder */
}

/* (e) LTI lag compensation of an MA_N in a ramp (lag N/2, slope estimated
   from the MA output itself):  y_c[k] = 1.5 y[k] - 0.5 y[k-N].
   (ready, no TODO: the "obvious" LTI fix that (e) puts to test)          */
static void lag_compensate(const float *ma_output_rpm, int number_of_samples,
                           int window_length, float *compensated_rpm)
{
    int k;
    for (k = 0; k < number_of_samples; k++)
        compensated_rpm[k] = k >= window_length
            ? 1.5f * ma_output_rpm[k] - 0.5f * ma_output_rpm[k - window_length]
            : ma_output_rpm[k];
}

/* (e) segment speed: N tooth samples (N = 30: 180 deg) measured as ONE time
   interval, n_seg = N / T_seg, T_seg = sum of the last N sample durations
   (a sample of r rpm lasts 1/r s). Averages TIMES, not speeds -- as an ECU. */
static void segment_speed(const float *input_rpm, int number_of_samples,
                          int window_length, float *segment_speed_rpm)
{
    int k;
    /* TODO (e): like moving_average(), but the running sum (double) is over
       the durations 1/input_rpm[k], and the output is window_length / sum. */
    (void)window_length;
    for (k = 0; k < number_of_samples; k++) segment_speed_rpm[k] = input_rpm[k];  /* placeholder */
}

/* (e) n_seg[k] is the speed at the middle of its segment, T_seg/2 ago.
   Acceleration from two adjacent segments, then extrapolate to now:
     dn/dt = (n_seg[k] - n_seg[k-N]) / ((T_seg[k] + T_seg[k-N]) / 2)
     n_hat = n_seg[k] + dn/dt * T_seg[k] / 2
   This extrapolates in TIME, lag_compensate() in tooth samples: compare
   their rows in the design table (Ex. 3.3 d).                            */
static void predict(const float *segment_speed_rpm, int number_of_samples,
                    int window_length, float *predicted_rpm)
{
    int k;
    /* TODO (e): the formulas above for k >= window_length, with
       T_seg = window_length / segment_speed_rpm[k] in s (same convention
       as segment_speed()), doubles inside; for k < window_length copy.    */
    (void)window_length;
    for (k = 0; k < number_of_samples; k++) predicted_rpm[k] = segment_speed_rpm[k];  /* placeholder */
}

/* asciiplot.h expects double; plots at most 200 samples */
static void plot_two_float_sequences(const float *first_sequence, const float *second_sequence,
                                     int number_of_samples, const char *title)
{
    static double first_as_double[200], second_as_double[200];
    int i;
    if (number_of_samples > 200) number_of_samples = 200;
    for (i = 0; i < number_of_samples; i++) {
        first_as_double[i] = first_sequence[i];
        second_as_double[i] = second_sequence[i];
    }
    ap_plot2(first_as_double, second_as_double, number_of_samples, title);
}

/* ---- evaluation against the true speed --------------------------------- */
/* The first 200 samples (start-up, sync) are skipped. */
static void print_constant_speed_stats(const char *name, const float *filter_output_rpm,
                                       int number_of_samples)
{
    double mean_rpm = 0, sum_of_squared_deviations = 0, min_rpm = 1e9, max_rpm = -1e9;
    int k, samples_evaluated = 0;
    for (k = 200; k < number_of_samples; k++) {
        mean_rpm += filter_output_rpm[k]; samples_evaluated++;
        if (filter_output_rpm[k] < min_rpm) min_rpm = filter_output_rpm[k];
        if (filter_output_rpm[k] > max_rpm) max_rpm = filter_output_rpm[k];
    }
    mean_rpm /= samples_evaluated;
    for (k = 200; k < number_of_samples; k++)
        sum_of_squared_deviations += (filter_output_rpm[k] - mean_rpm)
                                   * (filter_output_rpm[k] - mean_rpm);
    printf("  %-10s mean %7.1f  std %6.2f  min %7.1f  max %7.1f\n", name, mean_rpm,
           sqrt(sum_of_squared_deviations / samples_evaluated), min_rpm, max_rpm);
}

/* step 3000 -> 5000: samples until the output passes 4000 (50 %) and 4800 (90 %) */
static void print_step_response_stats(const char *name, const float *filter_output_rpm,
                                      int number_of_samples)
{
    int first_sample_after_step, k,
        first_sample_above_50_percent = -1, first_sample_above_90_percent = -1;
    for (first_sample_after_step = 0;
         first_sample_after_step < number_of_samples
         && true_speed_rpm[first_sample_after_step] < 4000.0;
         first_sample_after_step++) {}
    for (k = first_sample_after_step; k < number_of_samples; k++) {
        if (first_sample_above_50_percent < 0 && filter_output_rpm[k] >= 4000.0)
            first_sample_above_50_percent = k;
        if (first_sample_above_90_percent < 0 && filter_output_rpm[k] >= 4800.0) {
            first_sample_above_90_percent = k; break;
        }
    }
    printf("  %-10s 50%% after %3d samples, 90%% after %3d samples\n", name,
           first_sample_above_50_percent - first_sample_after_step,
           first_sample_above_90_percent - first_sample_after_step);
}

/* ramp: mean lag error over 3000..4000 rpm, in rpm, samples and ms
   (1 sample = 1/rpm s)                                                    */
static void print_ramp_lag_stats(const char *name, const float *filter_output_rpm,
                                 int number_of_samples)
{
    double mean_lag_error_rpm = 0.0, slope_rpm_per_sample = 0.0, mean_true_rpm = 0.0;
    int k, samples_evaluated = 0,
        first_sample_above_3000_rpm = -1, first_sample_above_4000_rpm = -1;
    for (k = 0; k < number_of_samples; k++) {
        if (first_sample_above_3000_rpm < 0 && true_speed_rpm[k] > 3000.0)
            first_sample_above_3000_rpm = k;
        if (first_sample_above_4000_rpm < 0 && true_speed_rpm[k] > 4000.0)
            first_sample_above_4000_rpm = k;
    }
    for (k = first_sample_above_3000_rpm; k < first_sample_above_4000_rpm; k++) {
        mean_lag_error_rpm += true_speed_rpm[k] - filter_output_rpm[k];
        mean_true_rpm += true_speed_rpm[k];
        samples_evaluated++;
    }
    mean_lag_error_rpm /= samples_evaluated; mean_true_rpm /= samples_evaluated;
    slope_rpm_per_sample = (true_speed_rpm[first_sample_above_4000_rpm]
                            - true_speed_rpm[first_sample_above_3000_rpm])
                         / (first_sample_above_4000_rpm - first_sample_above_3000_rpm);
    printf("  %-10s lag error %6.1f rpm = %5.2f samples = %5.2f ms at %4.0f rpm\n",
           name, mean_lag_error_rpm, mean_lag_error_rpm / slope_rpm_per_sample,
           mean_lag_error_rpm / slope_rpm_per_sample * 1e3 / mean_true_rpm,
           mean_true_rpm);
}

/* (e) relative error in the window 925..1075 rpm (30 samples = one ripple
   period); "ok" if max |error| < 0.5 %                                    */
static void print_design_error_stats(const char *name, const float *filter_output_rpm,
                                     int number_of_samples)
{
    double sum_of_errors_percent = 0.0, max_abs_error_percent = 0.0;
    int k, samples_evaluated = 0;
    for (k = 0; k < number_of_samples; k++) {
        double relative_error_percent;
        if (true_speed_rpm[k] < 925.0 || true_speed_rpm[k] > 1075.0) continue;
        relative_error_percent = 100.0 * (filter_output_rpm[k] - true_speed_rpm[k])
                                 / true_speed_rpm[k];
        sum_of_errors_percent += relative_error_percent; samples_evaluated++;
        if (fabs(relative_error_percent) > max_abs_error_percent)
            max_abs_error_percent = fabs(relative_error_percent);
    }
    printf("  %-16s mean error %+6.2f %%  max |error| %5.2f %%  %s\n", name,
           sum_of_errors_percent / samples_evaluated, max_abs_error_percent,
           max_abs_error_percent < 0.5 ? "ok" : "too large");
}

/* ---- the scenarios --------------------------------------------------------- */
static void run_all_scenarios(void)
{
    static const char *gap_mode_names[3] = {"naive gap", "gap once", "gap x3"};
    int number_of_samples, gap_mode, window_length;
    double alpha_equivalent_to_ma16 = 2.0 / 17.0;

    raw_speed_rpm = (float *)malloc(MAX_SPEED_SAMPLES * sizeof(float));
    true_speed_rpm = (float *)malloc(MAX_SPEED_SAMPLES * sizeof(float));
    filter_output_a_rpm = (float *)malloc(MAX_SPEED_SAMPLES * sizeof(float));
    filter_output_b_rpm = (float *)malloc(MAX_SPEED_SAMPLES * sizeof(float));
    sample_is_from_gap = (char *)malloc(MAX_SPEED_SAMPLES);
    if (!raw_speed_rpm || !true_speed_rpm || !filter_output_a_rpm || !filter_output_b_rpm
        || !sample_is_from_gap) { printf("out of memory\n"); return; }

    printf("(b) constant 3000 rpm, 1 s\n");
    for (gap_mode = 0; gap_mode < 3; gap_mode++) {
        number_of_samples = simulate_per_tooth_speed(0, 1.0, gap_mode);
        printf(" gap handling: %s (%d samples)\n", gap_mode_names[gap_mode], number_of_samples);
        print_constant_speed_stats("raw", raw_speed_rpm, number_of_samples);
        moving_average(raw_speed_rpm, number_of_samples, 16, filter_output_a_rpm);
        print_constant_speed_stats("MA16", filter_output_a_rpm, number_of_samples);
        moving_average(raw_speed_rpm, number_of_samples, 30, filter_output_a_rpm);
        print_constant_speed_stats("MA30", filter_output_a_rpm, number_of_samples);
        exp_smoother(raw_speed_rpm, number_of_samples, alpha_equivalent_to_ma16, filter_output_b_rpm);
        print_constant_speed_stats("EMA 2/17", filter_output_b_rpm, number_of_samples);
        if (gap_mode == GAP_MODE_NAIVE) {
            moving_average(raw_speed_rpm, number_of_samples, 16, filter_output_a_rpm);
            exp_smoother(raw_speed_rpm, number_of_samples, alpha_equivalent_to_ma16,
                         filter_output_b_rpm);
            ap_size(72, 14);
            plot_two_float_sequences(filter_output_a_rpm + 400, filter_output_b_rpm + 400, 180,
                     "naive gap: MA16 (*) and EMA 2/17 (o), 180 samples");
        }
        if (gap_mode == GAP_MODE_THREE_SAMPLES_X3) {
            moving_average(raw_speed_rpm, number_of_samples, 30, filter_output_a_rpm);
            plot_two_float_sequences(raw_speed_rpm + 400, filter_output_a_rpm + 400, 180,
                     "gap x3: raw (*) and MA30 (o), 180 samples = 3 revolutions");
        }
    }

    printf("\n(c) step 3000 -> 5000 rpm, gap x3\n");
    number_of_samples = simulate_per_tooth_speed(1, 1.0, GAP_MODE_THREE_SAMPLES_X3);
    for (window_length = 8; window_length <= 32; window_length *= 2) {
        char filter_name[32];
        sprintf(filter_name, "MA%d", window_length);
        moving_average(raw_speed_rpm, number_of_samples, window_length, filter_output_a_rpm);
        print_step_response_stats(filter_name, filter_output_a_rpm, number_of_samples);
        sprintf(filter_name, "EMA 2/%d", window_length + 1);
        exp_smoother(raw_speed_rpm, number_of_samples, 2.0 / (window_length + 1), filter_output_b_rpm);
        print_step_response_stats(filter_name, filter_output_b_rpm, number_of_samples);
    }
    {
        int first_sample_after_step;
        for (first_sample_after_step = 0;
             first_sample_after_step < number_of_samples
             && true_speed_rpm[first_sample_after_step] < 4000.0;
             first_sample_after_step++) {}
        moving_average(raw_speed_rpm, number_of_samples, 16, filter_output_a_rpm);
        exp_smoother(raw_speed_rpm, number_of_samples, alpha_equivalent_to_ma16, filter_output_b_rpm);
        plot_two_float_sequences(filter_output_a_rpm + first_sample_after_step - 10,
                                 filter_output_b_rpm + first_sample_after_step - 10, 60,
                 "step: MA16 (*) and EMA 2/17 (o), samples -10..49");
    }

    printf("\n(d) ramp 2000 -> 5000 rpm in 1 s (3000 rpm/s), gap x3\n");
    number_of_samples = simulate_per_tooth_speed(2, 1.4, GAP_MODE_THREE_SAMPLES_X3);
    for (window_length = 8; window_length <= 32; window_length *= 2) {
        char filter_name[32];
        sprintf(filter_name, "MA%d", window_length);
        moving_average(raw_speed_rpm, number_of_samples, window_length, filter_output_a_rpm);
        print_ramp_lag_stats(filter_name, filter_output_a_rpm, number_of_samples);
        sprintf(filter_name, "EMA 2/%d", window_length + 1);
        exp_smoother(raw_speed_rpm, number_of_samples, 2.0 / (window_length + 1), filter_output_b_rpm);
        print_ramp_lag_stats(filter_name, filter_output_b_rpm, number_of_samples);
    }

    printf("\n(e) design: 5000 rpm/s through 1000 rpm, error at 925..1075 rpm, gap x3\n");
    number_of_samples = simulate_per_tooth_speed(3, 0.37, GAP_MODE_THREE_SAMPLES_X3);
    {
        static const int ma_window_lengths[7] = {1, 2, 4, 8, 16, 30, 60};
        int i;
        for (i = 0; i < 7; i++) {
            char filter_name[32];
            sprintf(filter_name, "MA%d", ma_window_lengths[i]);
            moving_average(raw_speed_rpm, number_of_samples, ma_window_lengths[i],
                           filter_output_a_rpm);
            print_design_error_stats(filter_name, filter_output_a_rpm, number_of_samples);
        }
        exp_smoother(raw_speed_rpm, number_of_samples, 2.0 / 31.0, filter_output_b_rpm);
        print_design_error_stats("EMA 2/31", filter_output_b_rpm, number_of_samples);
        moving_average(raw_speed_rpm, number_of_samples, 30, filter_output_a_rpm);
        lag_compensate(filter_output_a_rpm, number_of_samples, 30, filter_output_b_rpm);
        print_design_error_stats("MA30 + comp.", filter_output_b_rpm, number_of_samples);
        segment_speed(raw_speed_rpm, number_of_samples, 30, filter_output_b_rpm);
        print_design_error_stats("segment 180", filter_output_b_rpm, number_of_samples);
        predict(filter_output_b_rpm, number_of_samples, 30, filter_output_a_rpm);
        print_design_error_stats("segment + pred.", filter_output_a_rpm, number_of_samples);
        {
            int first_sample_in_window;
            for (first_sample_in_window = 0;
                 first_sample_in_window < number_of_samples
                 && true_speed_rpm[first_sample_in_window] < 925.0;
                 first_sample_in_window++) {}
            moving_average(raw_speed_rpm, number_of_samples, 30, filter_output_b_rpm);
            plot_two_float_sequences(filter_output_b_rpm + first_sample_in_window - 60,
                                     filter_output_a_rpm + first_sample_in_window - 60, 120,
                   "(e) MA30 (*) and segment speed + prediction (o)");
        }
    }
}

/* The whole program runs ONCE in setup(). */
void setup()
{
    Serial.begin(115200);
    delay(100);              /* let the UART settle */
    run_all_scenarios();
    printf("\ndone.\n");
}

void loop() {}
