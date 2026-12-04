/*
 * Sheet 3, Exercise 3.1 -- convolution and smoothers in numbers
 * (student template)
 *
 * ESP32 used as a plain C computer: no circuit, runs once in setup() and
 * prints tables and ASCII plots (asciiplot.h) to the Serial Monitor.
 *
 * Your tasks (TODO map) -- recommended order: (a), (b), (c), (d)
 *  (a) run_experiment(), block (a): product table x[k] h[n-k], column sums.
 *  (b) ma_process_sample(), ema_process_sample() first (everything else
 *      uses them), then the four closed forms ma_impulse_response_formula()
 *      ... ema_step_response_formula().
 *  (c) smoother_characteristics(): noise gain, mean delay, sum(1-s);
 *      run_experiment(), block (c): the bisection on a.
 *  (d) frequency_response_at(): H(Omega) as a sum.
 *  Until a TODO is done the program still runs and prints trivial numbers.
 */
#include <stdio.h>           /* printf goes to the Serial Monitor on ESP32 */
#include <stdlib.h>
#include <math.h>
#include "asciiplot.h"

#define MAX_MA_LENGTH            64
#define IMPULSE_RESPONSE_LENGTH  1000   /* EMA a=15/17: a^1000 ~ 1e-55 */

/* .ino: all typedefs must precede the first function (auto-prototypes). */
typedef struct {
    int window_length, oldest_input_index;   /* index = slot to overwrite next */
    double last_inputs_ring_buffer[MAX_MA_LENGTH], running_sum;
} ma_filter_t;

typedef struct {
    double coefficient_a, last_output;       /* last_output = y[n-1] on entry */
} ema_filter_t;

typedef struct { double re, im; } complex_number_t;

/* At rest (all past inputs 0) -- required for h = S{delta}. */
static void ma_reset_to_rest(ma_filter_t *filter, int window_length)
{
    int i;
    filter->window_length = window_length;
    filter->oldest_input_index = 0;
    filter->running_sum = 0.0;
    for (i = 0; i < MAX_MA_LENGTH; i++) filter->last_inputs_ring_buffer[i] = 0.0;
}

/* y[n] = y[n-1] + (x[n] - x[n-N]) / N: 2 additions per sample for any N. */
static double ma_process_sample(ma_filter_t *filter, double new_input)
{
    /* TODO (b): running sum: add new_input, subtract the input of N samples
       ago (it sits at oldest_input_index -- read it BEFORE overwriting),
       store new_input there, advance the index modulo window_length,
       return running_sum / window_length.
         Check: column h_MA shows 0.0625 for n = 0..15, then 0.          */
    (void)filter;
    return new_input;        /* placeholder: passes the input through */
}

static void ema_reset_to_rest(ema_filter_t *filter, double coefficient_a)
{
    filter->coefficient_a = coefficient_a; filter->last_output = 0.0;
}

/* y[n] = a y[n-1] + (1-a) x[n]: infinite h for 2 multiplications. */
static double ema_process_sample(ema_filter_t *filter, double new_input)
{
    /* TODO (b): update filter->last_output and return it.
         Check: h_EMA[0] = 1 - a = 0.11765.                              */
    (void)filter;
    return new_input;        /* placeholder: passes the input through */
}

/* TODO (b): closed forms of h[n] and s[n] for n >= 0, read off the printed
   table and derived from the difference equation. The program prints the
   max. deviation from the iteration (~1e-16 when right).
     Hint EMA: compute h[n+1]/h[n] from the table.                       */
static double ma_impulse_response_formula(int n, int window_length)     { (void)n; (void)window_length; return 0.0; }
static double ma_step_response_formula(int n, int window_length)        { (void)n; (void)window_length; return 0.0; }
static double ema_impulse_response_formula(int n, double coefficient_a) { (void)n; (void)coefficient_a; return 0.0; }
static double ema_step_response_formula(int n, double coefficient_a)    { (void)n; (void)coefficient_a; return 0.0; }

/* Own LCG instead of rand(): same numbers on every platform (seed 4711). */
static unsigned random_generator_state = 4711u;
static double uniform_random_minus1_to_1(void)
{
    random_generator_state = random_generator_state * 1103515245u + 12345u;
    return (random_generator_state >> 1) / 1073741824.0 - 1.0;
}

/* prints rounding residue (e.g. -1e-17) and -0 as 0 */
static double zero_if_rounding_residue(double value) { return fabs(value) < 5e-9 ? 0.0 : value; }

/* first n with s[n] >= level, -1 if never; tolerance so 0.4999999999 counts */
static int first_index_reaching_level(const double *step_response, int length, double level)
{
    int i;
    for (i = 0; i < length; i++) if (step_response[i] >= level - 1e-12) return i;
    return -1;
}

/* response_kind 0: impulse, 1: step. ma_length > 0: MA, ma_length == 0: EMA */
static void compute_filter_response(int response_kind, int ma_length, double ema_coefficient,
                                    double *response_out, int number_of_samples)
{
    static ma_filter_t ma_filter;   /* static: keeps the stack small */
    ema_filter_t ema_filter;
    int i;
    if (ma_length > 0) ma_reset_to_rest(&ma_filter, ma_length); else ema_reset_to_rest(&ema_filter, ema_coefficient);
    for (i = 0; i < number_of_samples; i++) {
        double input_sample = response_kind == 0 ? (i == 0 ? 1.0 : 0.0) : 1.0;
        response_out[i] = ma_length > 0 ? ma_process_sample(&ma_filter, input_sample)
                                        : ema_process_sample(&ema_filter, input_sample);
    }
}

/* All results from h alone; returned through pointers. */
static void smoother_characteristics(const double *impulse_response, int length,
                                     double *dc_gain_out, double *noise_gain_out,
                                     double *mean_delay_out, double *step_error_area_out)
{
    double step_response_value = 0.0, noise_gain_sum = 0.0, mean_delay_sum = 0.0, step_error_sum = 0.0;
    int i;
    for (i = 0; i < length; i++) {
        step_response_value += impulse_response[i];
        /* TODO (c): accumulate noise_gain_sum = sum h^2, mean_delay_sum =
           sum n h[n] (n = i) and step_error_sum = sum (1 - s[n]).
             Check: MA16 gives noise gain 0.0625, D = 7.5.              */
    }
    *dc_gain_out = step_response_value; *noise_gain_out = noise_gain_sum;
    *mean_delay_out = mean_delay_sum; *step_error_area_out = step_error_sum;
}

/* Measured noise gain: output/input variance for white noise. */
static double measure_noise_gain_with_white_noise(int ma_length, double ema_coefficient, int number_of_samples)
{
    static ma_filter_t ma_filter;
    ema_filter_t ema_filter;
    double input_sum_of_squares = 0.0, output_sum_of_squares = 0.0;
    int i;
    if (ma_length > 0) ma_reset_to_rest(&ma_filter, ma_length); else ema_reset_to_rest(&ema_filter, ema_coefficient);
    for (i = 0; i < number_of_samples; i++) {
        double input_sample = uniform_random_minus1_to_1(),
               output_sample = ma_length > 0 ? ma_process_sample(&ma_filter, input_sample)
                                             : ema_process_sample(&ema_filter, input_sample);
        if (i >= 500) {      /* skip the start-up of the filter at rest */
            input_sum_of_squares += input_sample * input_sample;
            output_sum_of_squares += output_sample * output_sample;
        }
    }
    return output_sum_of_squares / input_sum_of_squares;
}

/* Ramp x[n] = n: returns y - x at the end (negative = lagging). */
static double measure_ramp_following_error(int ma_length, double ema_coefficient, int last_ramp_index)
{
    static ma_filter_t ma_filter;
    ema_filter_t ema_filter;
    double output_sample = 0.0;
    int i;
    if (ma_length > 0) ma_reset_to_rest(&ma_filter, ma_length); else ema_reset_to_rest(&ema_filter, ema_coefficient);
    for (i = 0; i <= last_ramp_index; i++)
        output_sample = ma_length > 0 ? ma_process_sample(&ma_filter, (double)i)
                                        : ema_process_sample(&ema_filter, (double)i);
    return output_sample - last_ramp_index;
}

static double ema_noise_gain_for_coefficient(double coefficient_a)
{
    static double ema_impulse_response[IMPULSE_RESPONSE_LENGTH];
    double dc_gain, noise_gain, mean_delay, step_error_area;
    compute_filter_response(0, 0, coefficient_a, ema_impulse_response, IMPULSE_RESPONSE_LENGTH);
    smoother_characteristics(ema_impulse_response, IMPULSE_RESPONSE_LENGTH,
                             &dc_gain, &noise_gain, &mean_delay, &step_error_area);
    return noise_gain;
}

static complex_number_t complex_divide(complex_number_t numerator, complex_number_t denominator)
{
    double denominator_magnitude_squared = denominator.re * denominator.re + denominator.im * denominator.im;
    complex_number_t quotient = { (numerator.re * denominator.re + numerator.im * denominator.im) / denominator_magnitude_squared,
                                  (numerator.im * denominator.re - numerator.re * denominator.im) / denominator_magnitude_squared };
    return quotient;
}

/* DTFT of h at one frequency -- must match what eigenfunction_test() measures. */
static complex_number_t frequency_response_at(const double *impulse_response, int length, double omega)
{
    complex_number_t H_of_omega = { 0.0, 0.0 };
    int k;
    /* TODO (d): H_of_omega = sum_k h[k] e^{-j omega k}, k = 0 .. length-1
       (Euler: e^{-j phi} = cos(phi) - j sin(phi)).
         Check: MA16 matches its y[n]/x[n] line; MA30 gives |H| ~ 0.    */
    (void)impulse_response; (void)length; (void)omega; (void)k;
    return H_of_omega;                            /* placeholder: 0 */
}

/* Feeds e^{j Omega n} as cos and sin through two filter copies (linear, real
   coefficients) and prints y/x once the start-up has decayed. */
static void eigenfunction_test(const char *filter_name, int ma_length, double ema_coefficient,
                               double omega, int first_printed_index)
{
    static ma_filter_t ma_for_cos_part, ma_for_sin_part;
    ema_filter_t ema_for_cos_part, ema_for_sin_part;
    int n;
    if (ma_length > 0) {
        ma_reset_to_rest(&ma_for_cos_part, ma_length);
        ma_reset_to_rest(&ma_for_sin_part, ma_length);
    } else {
        ema_reset_to_rest(&ema_for_cos_part, ema_coefficient);
        ema_reset_to_rest(&ema_for_sin_part, ema_coefficient);
    }
    printf("  %-10s y[n]/x[n] =", filter_name);
    for (n = 0; n < first_printed_index + 5; n++) {
        double input_cos = cos(omega * n), input_sin = sin(omega * n);
        complex_number_t input_value = { input_cos, input_sin }, output_value;
        output_value.re = ma_length > 0 ? ma_process_sample(&ma_for_cos_part, input_cos)
                                         : ema_process_sample(&ema_for_cos_part, input_cos);
        output_value.im = ma_length > 0 ? ma_process_sample(&ma_for_sin_part, input_sin)
                                         : ema_process_sample(&ema_for_sin_part, input_sin);
        if (n >= first_printed_index) {
            complex_number_t output_over_input = complex_divide(output_value, input_value);
            printf(" %.4f%+.4fj", zero_if_rounding_residue(output_over_input.re),
                   zero_if_rounding_residue(output_over_input.im));
        }
    }
    printf("\n");
}

static void run_experiment(void)
{
    /* static: 24 KB would overflow the 8 KB stack of the ESP32 loop task */
    static double impulse_response_1[IMPULSE_RESPONSE_LENGTH], impulse_response_3[IMPULSE_RESPONSE_LENGTH],
                  impulse_response_2[IMPULSE_RESPONSE_LENGTH];
    const double ema_coefficient_like_ma16 = 15.0 / 17.0;  /* alpha = 2/(N+1) */
    int i, n;

    /* ---- (a) product table ---- */
    {
        double input_x[4] = { 1, 2, 0, -1 }, impulse_response_h[3] = { 1, -1, 0.5 }, output_y[6] = { 0 };
        int length_x = 4, length_h = 3, length_y = length_x + length_h - 1, k;
        double sum_x = 0, sum_h = 0, sum_y = 0;
        printf("(a) table of products x[k] h[n-k]\n      k  x[k] |");
        for (n = 0; n < length_y; n++) printf("  n=%d  ", n);
        printf("\n");
        for (k = 0; k < length_x; k++) {
            printf("    %3d %5g |", k, input_x[k]);
            for (n = 0; n < length_y; n++) {
                /* TODO (a): only if 0 <= n-k < length_h (else undefined
                   behaviour!): product x[k] h[n-k], add it to output_y[n],
                   print it with printf(" %6.2f", zero_if_rounding_residue(product));
                   otherwise print "      ."                              */
                (void)impulse_response_h; (void)length_h;
                printf("      .");                /* placeholder: empty */
            }
            printf("\n");
        }
        printf("    y[n]       |");
        for (n = 0; n < length_y; n++) printf(" %6.2f", zero_if_rounding_residue(output_y[n]));
        printf("\n");
        for (i = 0; i < length_x; i++) sum_x += input_x[i];
        for (i = 0; i < length_h; i++) sum_h += impulse_response_h[i];
        for (i = 0; i < length_y; i++) sum_y += output_y[i];
        printf("    sum y = %g,  sum x * sum h = %g * %g = %g\n", sum_y, sum_x, sum_h, sum_x * sum_h);
    }

    /* ---- (b) impulse and step responses by iteration ---- */
    {
        const int ma_length = 16, samples_computed = 40;
        double ma_impulse_response[40], ma_step_response[40], ema_impulse_response[40], ema_step_response[40];
        double max_deviation = 0.0;
        compute_filter_response(0, ma_length, 0, ma_impulse_response, samples_computed);
        compute_filter_response(1, ma_length, 0, ma_step_response, samples_computed);
        compute_filter_response(0, 0, ema_coefficient_like_ma16, ema_impulse_response, samples_computed);
        compute_filter_response(1, 0, ema_coefficient_like_ma16, ema_step_response, samples_computed);
        printf("\n(b) responses by iteration, MA16 and EMA a = 15/17\n");
        printf("     n    h_MA     s_MA     h_EMA    s_EMA\n");
        for (n = 0; n < 24; n++)
            printf("    %2d  %.5f  %.5f  %.5f  %.5f\n", n, ma_impulse_response[n], ma_step_response[n],
                   ema_impulse_response[n], ema_step_response[n]);
        for (n = 0; n < samples_computed; n++) {
            double deviations[4] = {
                ma_impulse_response[n]  - ma_impulse_response_formula(n, ma_length),
                ma_step_response[n]     - ma_step_response_formula(n, ma_length),
                ema_impulse_response[n] - ema_impulse_response_formula(n, ema_coefficient_like_ma16),
                ema_step_response[n]    - ema_step_response_formula(n, ema_coefficient_like_ma16) };
            for (i = 0; i < 4; i++) if (fabs(deviations[i]) > max_deviation) max_deviation = fabs(deviations[i]);
        }
        printf("    max |iteration - closed form| over n = 0..%d: %.2e\n", samples_computed - 1, max_deviation);
        printf("    MA16      : 50%% at n = %2d, 90%% at n = %2d\n",
               first_index_reaching_level(ma_step_response, samples_computed, 0.5),
               first_index_reaching_level(ma_step_response, samples_computed, 0.9));
        printf("    EMA 15/17 : 50%% at n = %2d, 90%% at n = %2d\n",
               first_index_reaching_level(ema_step_response, samples_computed, 0.5),
               first_index_reaching_level(ema_step_response, samples_computed, 0.9));
        ap_size(60, 12);
        ap_plot2(ma_step_response, ema_step_response, samples_computed, "(b) step responses: MA16 (*), EMA 15/17 (o)");
    }

    /* ---- (c) noise gain, mean delay, ramp lag: computed from h vs measured ---- */
    {
        double dc_gain, noise_gain, mean_delay, step_error_area;
        int ma_length;
        printf("\n(c) characteristics (from the computed impulse responses)\n");
        printf("    filter      sum h   noise gain  meas.(noise)  D=sum n h  sum(1-s)  ramp lag\n");
        compute_filter_response(0, 16, 0, impulse_response_1, IMPULSE_RESPONSE_LENGTH);
        smoother_characteristics(impulse_response_1, IMPULSE_RESPONSE_LENGTH,
                                 &dc_gain, &noise_gain, &mean_delay, &step_error_area);
        printf("    MA16       %.4f    %.5f     %.5f      %7.3f   %7.3f   %7.3f\n",
               dc_gain, noise_gain, measure_noise_gain_with_white_noise(16, 0, 20000), mean_delay, step_error_area,
               -measure_ramp_following_error(16, 0, 400));
        compute_filter_response(0, 0, ema_coefficient_like_ma16, impulse_response_1, IMPULSE_RESPONSE_LENGTH);
        smoother_characteristics(impulse_response_1, IMPULSE_RESPONSE_LENGTH,
                                 &dc_gain, &noise_gain, &mean_delay, &step_error_area);
        printf("    EMA 15/17  %.4f    %.5f     %.5f      %7.3f   %7.3f   %7.3f\n",
               dc_gain, noise_gain, measure_noise_gain_with_white_noise(0, ema_coefficient_like_ma16, 20000), mean_delay,
               step_error_area, -measure_ramp_following_error(0, ema_coefficient_like_ma16, 400));

        /* Which EMA smooths noise exactly as well as MA_N? NG(a) is monotonic. */
        printf("\n    EMA with the noise gain of MA_N (bisection on a)\n");
        printf("      N   NG(MA)    D(MA)   a (bisection)  (N-1)/(N+1)   D(EMA)\n");
        for (ma_length = 4; ma_length <= 32; ma_length *= 2) {
            double a_lower = 0.0, a_upper = 0.999, a_middle = 0.5, ema_mean_delay;
            int bisection_iteration;
            compute_filter_response(0, ma_length, 0, impulse_response_1, IMPULSE_RESPONSE_LENGTH);
            smoother_characteristics(impulse_response_1, IMPULSE_RESPONSE_LENGTH,
                                 &dc_gain, &noise_gain, &mean_delay, &step_error_area);
            for (bisection_iteration = 0; bisection_iteration < 40; bisection_iteration++) {
                a_middle = 0.5 * (a_lower + a_upper);
                /* TODO (c): compare ema_noise_gain_for_coefficient(a_middle)
                   with noise_gain of the MA and move a_lower or a_upper to
                   a_middle (NG(a) decreases with a).                    */
                (void)a_lower; (void)a_upper; (void)ema_noise_gain_for_coefficient;
            }
            compute_filter_response(0, 0, a_middle, impulse_response_2, IMPULSE_RESPONSE_LENGTH);
            smoother_characteristics(impulse_response_2, IMPULSE_RESPONSE_LENGTH,
                                 &dc_gain, &noise_gain, &ema_mean_delay, &step_error_area);
            printf("     %2d   %.5f  %6.3f   %.8f     %.8f    %6.3f\n", ma_length, 1.0 / ma_length, mean_delay,
                   a_middle, (ma_length - 1.0) / (ma_length + 1.0), ema_mean_delay);
        }
    }

    /* ---- (d) eigenfunction and |H|; Omega = 2 pi/30 = 2nd engine order
       on the 60-tooth wheel (one sample per tooth) ---- */
    {
        double omega_2nd_order = 2.0 * M_PI / 30.0;
        int engine_order;
        printf("\n(d) x[n] = exp(j Omega n), Omega = 2 pi/30 (2nd engine order)\n");
        eigenfunction_test("MA16", 16, 0, omega_2nd_order, 300);
        eigenfunction_test("MA30", 30, 0, omega_2nd_order, 300);
        eigenfunction_test("EMA 15/17", 0, ema_coefficient_like_ma16, omega_2nd_order, 300);
        printf("    H(Omega) = sum h[k] e^{-j Omega k}:\n");
        compute_filter_response(0, 16, 0, impulse_response_1, IMPULSE_RESPONSE_LENGTH);
        {
            complex_number_t H_of_omega = frequency_response_at(impulse_response_1, IMPULSE_RESPONSE_LENGTH, omega_2nd_order);
            printf("  MA16      H = %.4f%+.4fj  |H| = %.4f\n", zero_if_rounding_residue(H_of_omega.re),
                   zero_if_rounding_residue(H_of_omega.im), hypot(H_of_omega.re, H_of_omega.im));
        }
        compute_filter_response(0, 30, 0, impulse_response_2, IMPULSE_RESPONSE_LENGTH);
        {
            complex_number_t H_of_omega = frequency_response_at(impulse_response_2, IMPULSE_RESPONSE_LENGTH, omega_2nd_order);
            printf("  MA30      H = %.4f%+.4fj  |H| = %.2e\n", zero_if_rounding_residue(H_of_omega.re),
                   zero_if_rounding_residue(H_of_omega.im), hypot(H_of_omega.re, H_of_omega.im));
        }
        compute_filter_response(0, 0, ema_coefficient_like_ma16, impulse_response_3, IMPULSE_RESPONSE_LENGTH);
        {
            complex_number_t H_of_omega = frequency_response_at(impulse_response_3, IMPULSE_RESPONSE_LENGTH, omega_2nd_order);
            printf("  EMA 15/17 H = %.4f%+.4fj  |H| = %.4f\n", zero_if_rounding_residue(H_of_omega.re),
                   zero_if_rounding_residue(H_of_omega.im), hypot(H_of_omega.re, H_of_omega.im));
        }
        /* engine order m = m periods per 60 samples: Omega = 2 pi m / 60 */
        printf("\n    |H| at the engine orders (60 samples per revolution)\n");
        printf("    order  Omega    MA16    MA30    EMA 15/17\n");
        for (engine_order = 1; engine_order <= 6; engine_order++) {
            double omega_of_order = 2.0 * M_PI * engine_order / 60.0;
            complex_number_t H_ma16 = frequency_response_at(impulse_response_1, IMPULSE_RESPONSE_LENGTH, omega_of_order),
                             H_ma30 = frequency_response_at(impulse_response_2, IMPULSE_RESPONSE_LENGTH, omega_of_order),
                             H_ema  = frequency_response_at(impulse_response_3, IMPULSE_RESPONSE_LENGTH, omega_of_order);
            printf("     %d    %.4f   %.4f  %.4f  %.4f\n", engine_order, omega_of_order, hypot(H_ma16.re, H_ma16.im),
                   hypot(H_ma30.re, H_ma30.im), hypot(H_ema.re, H_ema.im));
        }
    }
}

/* Runs once in setup(); the ESP32 is used as a "C computer". */
void setup()
{
    Serial.begin(115200);
    delay(100);              /* let the UART settle */
    run_experiment();
    printf("\ndone.\n");
}

void loop() {}
