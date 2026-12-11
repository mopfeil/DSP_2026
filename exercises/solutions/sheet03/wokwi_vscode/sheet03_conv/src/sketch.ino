/*
 * Sheet 3, Exercise 3.2 -- convolution engine (REFERENCE SOLUTION)
 *
 * ESP32 as a plain C computer (no circuit): runs once in setup() and prints
 * to the Serial Monitor. ESP32 instead of Uno: enough RAM and a real 64-bit
 * double. Solution map:
 *  (a) convolve(): double loop, index limits computed once per output sample.
 *  (b) no code: the tests are ready (deviations of a few 1e-15).
 *  (c) exponential_smoother_recursive(); in (c) h[n] = (1-a) a^n.
 *  (d) no code: triangle of length 15, centroid 7 = 2 x 3.5.
 */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "asciiplot.h"

#define MAX_LONG_SEQUENCE_LENGTH 1200   /* part (c): 1000 + 160 - 1 samples */
#define MAX_SHORT_SEQUENCE_LENGTH 256

/* Full linear convolution; returns the output length. One routine for all
   experiments, so (a) and (b) test the same code. */
static int convolve(const double *input_signal, int input_length,
                    const double *impulse_response, int impulse_response_length,
                    double *output_signal)
{
    int output_index, k,
        output_length = input_length + impulse_response_length - 1;
    for (output_index = 0; output_index < output_length; output_index++) {
        /* both input_signal[k] and impulse_response[output_index - k] must
           exist; limits once per output sample, C does not check bounds */
        int first_valid_k = output_index - impulse_response_length + 1 > 0
                          ? output_index - impulse_response_length + 1 : 0;
        int last_valid_k = output_index < input_length - 1
                         ? output_index : input_length - 1;
        double sum_of_products = 0.0;
        for (k = first_valid_k; k <= last_valid_k; k++)
            sum_of_products += input_signal[k] * impulse_response[output_index - k];
        output_signal[output_index] = sum_of_products;
    }
    return output_length;
}

/* Own LCG instead of rand(): the same test data in every run. */
static unsigned random_generator_state = 4711u;
static double uniform_random_minus1_to_1(void)
{
    random_generator_state = random_generator_state * 1103515245u + 12345u;
    return (random_generator_state >> 1) / 1073741824.0 - 1.0;
}

static double max_absolute_difference(const double *first_sequence,
                                      const double *second_sequence, int length)
{
    double largest_difference = 0.0;
    int i;
    for (i = 0; i < length; i++)
        if (fabs(first_sequence[i] - second_sequence[i]) > largest_difference)
            largest_difference = fabs(first_sequence[i] - second_sequence[i]);
    return largest_difference;
}

static void print_sequence(const char *label, const double *values, int length)
{
    int i;
    printf("%s =", label);
    for (i = 0; i < length; i++) printf(" %g", values[i]);
    printf("\n");
}

/* y[n] = a y[n-1] + (1-a) x[n], at rest (y[-1] = 0): the IIR form needs
   one state variable instead of a long impulse response. */
static void exponential_smoother_recursive(const double *input_signal, int length,
                                           double smoothing_coefficient,
                                           double *output_signal)
{
    int i;
    double smoother_state = 0.0;
    for (i = 0; i < length; i++) {
        smoother_state = smoothing_coefficient * smoother_state
                       + (1.0 - smoothing_coefficient) * input_signal[i];
        output_signal[i] = smoother_state;
    }
}

static void run_all_experiments(void)
{
    /* static, not local: 3 x 1200 doubles would overflow the 8 KB stack
       of the Arduino loop task */
    static double input_signal[MAX_LONG_SEQUENCE_LENGTH],
                  first_result[MAX_LONG_SEQUENCE_LENGTH],
                  second_result[MAX_LONG_SEQUENCE_LENGTH];
    static double impulse_response[MAX_SHORT_SEQUENCE_LENGTH],
                  other_impulse_response[MAX_SHORT_SEQUENCE_LENGTH],
                  first_intermediate[MAX_SHORT_SEQUENCE_LENGTH],
                  second_intermediate[MAX_SHORT_SEQUENCE_LENGTH],
                  impulse_response_sum[MAX_SHORT_SEQUENCE_LENGTH];
    int i, output_length, truncation_length;

    /* (a) example of Ex. 3.1 a): small known case first */
    {
        double example_input[4] = { 1, 2, 0, -1 },
               example_impulse_response[3] = { 1, -1, 0.5 },
               example_output[6];
        output_length = convolve(example_input, 4, example_impulse_response, 3,
                                 example_output);
        printf("(a) x * h for the example of Ex. 3.1:\n");
        print_sequence("    x", example_input, 4);
        print_sequence("    h", example_impulse_response, 3);
        print_sequence("    y", example_output, output_length);
    }

    /* (b) random data: "nice" numbers give exact results and prove nothing */
    for (i = 0; i < 200; i++) input_signal[i] = uniform_random_minus1_to_1();
    for (i = 0; i < 50; i++)  impulse_response[i] = uniform_random_minus1_to_1();
    for (i = 0; i < 30; i++)  other_impulse_response[i] = uniform_random_minus1_to_1();
    convolve(input_signal, 200, impulse_response, 50, first_result);
    convolve(impulse_response, 50, input_signal, 200, second_result);
    printf("\n(b) commutativity   max|x*h - h*x|             = %.2e\n",
           max_absolute_difference(first_result, second_result, 249));
    convolve(input_signal, 200, impulse_response, 50, first_intermediate);
    convolve(first_intermediate, 249, other_impulse_response, 30, first_result);
    convolve(impulse_response, 50, other_impulse_response, 30, second_intermediate);
    convolve(input_signal, 200, second_intermediate, 79, second_result);
    printf("    associativity   max|(x*h)*g - x*(h*g)|     = %.2e\n",
           max_absolute_difference(first_result, second_result, 278));
    /* sums need equal lengths: shorter sequences are padded with zeros */
    for (i = 0; i < 50; i++)
        impulse_response_sum[i] = impulse_response[i]
                                + (i < 30 ? other_impulse_response[i] : 0.0);
    convolve(input_signal, 200, impulse_response_sum, 50, first_result);
    convolve(input_signal, 200, impulse_response, 50, first_intermediate);
    convolve(input_signal, 200, other_impulse_response, 30, second_intermediate);
    for (i = 0; i < 249; i++)
        second_result[i] = first_intermediate[i]
                         + (i < 229 ? second_intermediate[i] : 0.0);
    printf("    distributivity  max|x*(h+g) - (x*h + x*g)| = %.2e\n",
           max_absolute_difference(first_result, second_result, 249));

    /* (c) recursion vs. convolution with the impulse response truncated
       to truncation_length samples */
    {
        double smoothing_coefficient = 0.9;
        int input_length = 1000;
        /* step at n = 100 plus noise of +-0.2 */
        for (i = 0; i < input_length; i++)
            input_signal[i] = (i >= 100 ? 1.0 : 0.0) + 0.2 * uniform_random_minus1_to_1();
        exponential_smoother_recursive(input_signal, input_length,
                                       smoothing_coefficient, first_result);
        printf("\n(c) exponential smoother a = %.2f, %d samples\n",
               smoothing_coefficient, input_length);
        printf("      L   max|recursive - conv|   a^L      mult./sample\n");
        for (truncation_length = 10; truncation_length <= 160; truncation_length *= 2) {
            /* solution: h[n] = (1-a) a^n */
            for (i = 0; i < truncation_length; i++)
                impulse_response[i] = (1.0 - smoothing_coefficient)
                                    * pow(smoothing_coefficient, i);
            convolve(input_signal, input_length, impulse_response,
                     truncation_length, second_result);
            printf("    %3d   %.3e           %.3e   %d (recursion: 2)\n",
                   truncation_length,
                   max_absolute_difference(first_result, second_result, input_length),
                   pow(smoothing_coefficient, truncation_length), truncation_length);
        }
        /* step response vs. the closed form of Ex. 3.1 b) */
        for (i = 0; i < 60; i++) input_signal[i] = 1.0;
        exponential_smoother_recursive(input_signal, 60, smoothing_coefficient,
                                       first_result);
        for (i = 0; i < 60; i++)
            second_result[i] = 1.0 - pow(smoothing_coefficient, i + 1);
        printf("    step response vs. 1 - a^(n+1): max deviation %.2e\n",
               max_absolute_difference(first_result, second_result, 60));
    }

    /* (d) cascade of two 8-point moving averages = one filter h * h */
    {
        int moving_average_length = 8;
        for (i = 0; i < moving_average_length; i++)
            impulse_response[i] = 1.0 / moving_average_length;
        output_length = convolve(impulse_response, moving_average_length,
                                 impulse_response, moving_average_length,
                                 other_impulse_response);
        /* times 64 = 1/(1/8)^2 shows the integer pattern */
        printf("\n(d) h_MA8 * h_MA8 (length %d), times 64:", output_length);
        for (i = 0; i < output_length; i++)
            printf(" %g", 64.0 * other_impulse_response[i]);
        printf("\n");
        ap_size(60, 10);
        ap_stem(other_impulse_response, output_length,
                "(d) impulse response of two cascaded 8-point MAs");
        for (i = 0; i < 40; i++) input_signal[i] = i >= 5 ? 1.0 : 0.0;
        convolve(input_signal, 40, impulse_response, moving_average_length,
                 first_result);
        convolve(input_signal, 40, other_impulse_response, output_length,
                 second_result);
        ap_size(60, 12);
        ap_plot2(first_result, second_result, 40,
                 "(d) step response: one MA8 (*), cascade (o)");
        {
            double dc_gain = 0.0, first_moment = 0.0;
            for (i = 0; i < output_length; i++) {
                dc_gain += other_impulse_response[i];
                first_moment += i * other_impulse_response[i];
            }
            printf("    sum of h*h = %.6f, centroid = %.2f samples "
                   "(one MA8: %.2f)\n", dc_gain, first_moment / dc_gain,
                   (moving_average_length - 1) / 2.0);
        }
    }
}

/* the whole program runs once in setup() */
void setup()
{
    Serial.begin(115200);
    delay(100);
    run_all_experiments();
    printf("\ndone.\n");
}

void loop() {}
