/*
 * Sheet 4, Exercise 4.4 -- Time domain vs. crank-angle domain
 * (REFERENCE SOLUTION)
 *
 * ESP32 used as a plain C computer: no circuit, runs once in setup() and
 * prints results and ASCII plots to the Serial Monitor.
 *
 * The virtual engine accelerates from 1500 to 4500 rpm within 0.5 s. What an
 * ECU records: the ion current sampled at 50 kHz, the rising 60-2 crank
 * edges time-stamped by an input-capture timer (stamp = first timer tick at
 * or after the edge), and the cam level latched at every edge.
 * The program
 *   a) assigns a crank angle to every edge (gap detection + cam),
 *   b) resamples the signal onto an equidistant crank-angle grid
 *      (angle -> time via the edges, time -> value via the samples),
 *   c) compares cycle-to-cycle similarity in both domains.
 * The true angle is used only to grade the grid, never to compute it.
 *
 * RAM: ~196 KB of heap arrays; samples as int16 (0.1 mV/LSB), grid as
 * float. With double everywhere it would not fit. double is emulated in
 * software on the ESP32, so the run takes a few seconds.
 *
 * Solution map
 *  (a)  run_simulation_and_analysis(), block "a)": ratio test for the gap,
 *       first gap -> 0 or 360 deg from the cam, then +6 / +18 deg per edge.
 *  (b2) signal_value_at_time(): linear interpolation between two samples.
 *  (b1) run_simulation_and_analysis(), block "b)": edge index moves forward,
 *       time interpolated linearly between two edges.
 *  (c)-(e) no code: interpret the table/plots, short calculations.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include "engine_signals.h"
#include "asciiplot.h"

#define SAMPLING_RATE_HZ        50000.0
#define RECORD_LENGTH_S         0.5
#define NUMBER_OF_SAMPLES       25000    /* = SAMPLING_RATE_HZ * RECORD_LENGTH_S */
#define CAPTURE_TIMER_TICK_S    2e-6     /* part b: change to 20e-6 and rerun */
#define START_RPM               1500.0
#define END_RPM                 4500.0
#define ANGLE_GRID_STEP_DEG     0.5
#define GRID_POINTS_PER_CYCLE   1440     /* = 720 / ANGLE_GRID_STEP_DEG */
#define MAX_CRANK_EDGES         2000     /* 0.5 s: ~1450 */
#define MAX_GRID_POINTS         18000    /* 0.5 s: ~17200 */
#define MAX_CYCLES              (MAX_GRID_POINTS / GRID_POINTS_PER_CYCLE + 1)
#define VOLTS_PER_LSB           1e-4
#define TRUE_ANGLE_DECIMATION   5        /* true angle stored every 5th sample */

/* Long arrays live on the heap (allocated in run_simulation_and_analysis()):
   the static RAM segment of the ESP32 is too small for them. */
static int16_t *ion_samples_lsb;
static double  *true_angle_decimated_deg;
static double  *edge_time_s;           /* double: 0.5 s in 2 us steps needs > 7 digits */
static char    *cam_level_at_edge;
static double  *edge_angle_deg;        /* unwrapped, never reset at 720 */
static float   *signal_on_angle_grid;  /* volts */
static double   cycle_start_time_s[MAX_CYCLES + 1];

/* Linear interpolation between the samples around query_time_s: the grid
   angles fall at arbitrary times, almost never exactly on a sample. */
static double signal_value_at_time(double query_time_s)
{
    double position_in_samples = query_time_s * SAMPLING_RATE_HZ;
    int sample_before = (int)floor(position_in_samples);
    if (sample_before < 0) sample_before = 0;
    if (sample_before > NUMBER_OF_SAMPLES - 2) sample_before = NUMBER_OF_SAMPLES - 2;
    return VOLTS_PER_LSB * (ion_samples_lsb[sample_before]
                            + (ion_samples_lsb[sample_before + 1] - ion_samples_lsb[sample_before])
                              * (position_in_samples - sample_before));
}

/* Ground truth for grading only: same interpolation on the decimated table. */
static double true_crank_angle_at_time(double query_time_s)
{
    double position_in_table = query_time_s * SAMPLING_RATE_HZ / TRUE_ANGLE_DECIMATION;
    int entry_before = (int)floor(position_in_table);
    if (entry_before > (NUMBER_OF_SAMPLES - 1) / TRUE_ANGLE_DECIMATION - 1)
        entry_before = (NUMBER_OF_SAMPLES - 1) / TRUE_ANGLE_DECIMATION - 1;
    return true_angle_decimated_deg[entry_before]
           + (true_angle_decimated_deg[entry_before + 1] - true_angle_decimated_deg[entry_before])
             * (position_in_table - entry_before);
}

/* Pearson correlation coefficient (1 = same shape, independent of offset
   and gain). Two passes: the one-pass formula subtracts large, nearly
   equal numbers and loses digits. Float and int16 versions: C has no
   templates. */
static double correlation_float(const float *a, const float *b, int length)
{
    double mean_a = 0, mean_b = 0, sum_ab = 0, sum_aa = 0, sum_bb = 0;
    int i;
    for (i = 0; i < length; i++) { mean_a += a[i]; mean_b += b[i]; }
    mean_a /= length; mean_b /= length;
    for (i = 0; i < length; i++) {
        sum_ab += (a[i] - mean_a) * (b[i] - mean_b);
        sum_aa += (a[i] - mean_a) * (a[i] - mean_a);
        sum_bb += (b[i] - mean_b) * (b[i] - mean_b);
    }
    return sum_ab / sqrt(sum_aa * sum_bb);
}
/* The LSB scale cancels in the coefficient: no conversion to volts. */
static double correlation_int16(const int16_t *a, const int16_t *b, int length)
{
    double mean_a = 0, mean_b = 0, sum_ab = 0, sum_aa = 0, sum_bb = 0;
    int i;
    for (i = 0; i < length; i++) { mean_a += a[i]; mean_b += b[i]; }
    mean_a /= length; mean_b /= length;
    for (i = 0; i < length; i++) {
        sum_ab += (a[i] - mean_a) * (b[i] - mean_b);
        sum_aa += (a[i] - mean_a) * (a[i] - mean_a);
        sum_bb += (b[i] - mean_b) * (b[i] - mean_b);
    }
    return sum_ab / sqrt(sum_aa * sum_bb);
}

/* Min and max of every plot column (output: min0, max0, min1, max1, ...).
   The envelope keeps short peaks visible; plain decimation would miss them.
   long: column * length must not overflow on a 16-bit-int platform. */
#define PLOT_WIDTH_CHARS 72
static void min_max_envelope_float(double *envelope, const float *values, int length)
{
    int column, i;
    for (column = 0; column < PLOT_WIDTH_CHARS; column++) {
        int column_first = (int)((long)column * length / PLOT_WIDTH_CHARS),
            column_end = (int)((long)(column + 1) * length / PLOT_WIDTH_CHARS);
        double column_min = values[column_first], column_max = values[column_first];
        for (i = column_first + 1; i < column_end; i++) {
            if (values[i] < column_min) column_min = values[i];
            if (values[i] > column_max) column_max = values[i];
        }
        envelope[2 * column] = column_min; envelope[2 * column + 1] = column_max;
    }
}
static void min_max_envelope_int16_to_volts(double *envelope, const int16_t *values, int length)
{
    int column, i;
    for (column = 0; column < PLOT_WIDTH_CHARS; column++) {
        int column_first = (int)((long)column * length / PLOT_WIDTH_CHARS),
            column_end = (int)((long)(column + 1) * length / PLOT_WIDTH_CHARS);
        double column_min = values[column_first], column_max = values[column_first];
        for (i = column_first + 1; i < column_end; i++) {
            if (values[i] < column_min) column_min = values[i];
            if (values[i] > column_max) column_max = values[i];
        }
        envelope[2 * column] = column_min * VOLTS_PER_LSB;
        envelope[2 * column + 1] = column_max * VOLTS_PER_LSB;
    }
}

/* Two envelopes in one canvas with a COMMON y range, so that their shapes
   can be compared ('o' drawn on top of '*'). */
static void plot_two_envelopes(const double *envelope_star, const double *envelope_circle,
                               double x_axis_left, double x_axis_right, const char *title)
{
    static char canvas[200 * 80];   /* static: the Arduino task stack has only 8 KB */
    double y_min, y_max, y_min_circle, y_max_circle;
    ap_size(PLOT_WIDTH_CHARS, 20);
    ap_range(envelope_star, 2 * PLOT_WIDTH_CHARS, &y_min, &y_max);
    ap_range(envelope_circle, 2 * PLOT_WIDTH_CHARS, &y_min_circle, &y_max_circle);
    if (y_min_circle < y_min) y_min = y_min_circle;
    if (y_max_circle > y_max) y_max = y_max_circle;
    ap_clear(canvas, y_min, y_max);
    ap_curve(canvas, envelope_star, 2 * PLOT_WIDTH_CHARS, y_min, y_max, '*');
    ap_curve(canvas, envelope_circle, 2 * PLOT_WIDTH_CHARS, y_min, y_max, 'o');
    ap_print(canvas, y_min, y_max, x_axis_left, x_axis_right, title);
}

/* Simulates the measurement, then parts a) .. c); prints all results. */
static void run_simulation_and_analysis(void)
{
    es_engine_t engine;
    int sample, edge, number_of_edges = 0, first_reference_edge = -1,
        number_of_grid_points, cycle, number_of_complete_cycles, samples_per_first_cycle;
    /* engine.theta restarts at 0 every 720 deg; this offset unwraps it */
    double unwrap_offset_deg = 0.0, sample_period_s = 1.0 / SAMPLING_RATE_HZ;

    /* cast needed: the .ino file is compiled as C++ */
    ion_samples_lsb = (int16_t *)malloc(NUMBER_OF_SAMPLES * sizeof(int16_t));
    true_angle_decimated_deg =
        (double *)malloc(((NUMBER_OF_SAMPLES - 1) / TRUE_ANGLE_DECIMATION + 1) * sizeof(double));
    edge_time_s = (double *)malloc(MAX_CRANK_EDGES * sizeof(double));
    edge_angle_deg = (double *)malloc(MAX_CRANK_EDGES * sizeof(double));
    cam_level_at_edge = (char *)malloc(MAX_CRANK_EDGES);
    signal_on_angle_grid = (float *)malloc(MAX_GRID_POINTS * sizeof(float));
    if (!ion_samples_lsb || !true_angle_decimated_deg || !edge_time_s || !edge_angle_deg
        || !cam_level_at_edge || !signal_on_angle_grid) {
        printf("out of memory\n");
        return;
    }

    /* ------------- simulation (given) -------------------------------- */
    /* Per sample period: sample, advance the engine on the speed ramp,
       time-stamp all crank edges inside this step. */
    es_init(&engine, START_RPM, 7u);
    engine.knock_prob = 0.0;            /* every cycle has the same ion shape */
    for (sample = 0; sample < NUMBER_OF_SAMPLES; sample++) {
        double sample_time_s = sample * sample_period_s, angle_before_step, angle_after_step;
        long tooth_position;
        ion_samples_lsb[sample] = (int16_t)lround(es_ion(&engine) / VOLTS_PER_LSB);
        if (sample % TRUE_ANGLE_DECIMATION == 0)
            true_angle_decimated_deg[sample / TRUE_ANGLE_DECIMATION] = unwrap_offset_deg + engine.theta;
        engine.rpm = START_RPM + (END_RPM - START_RPM) * sample_time_s / RECORD_LENGTH_S;
        angle_before_step = unwrap_offset_deg + engine.theta;
        es_advance(&engine, sample_period_s);
        if (unwrap_offset_deg + engine.theta < angle_before_step) unwrap_offset_deg += 720.0;
        angle_after_step = unwrap_offset_deg + engine.theta;
        /* rising edges at multiples of 6 deg in (before, after]; tooth
           positions 58, 59 of each revolution are missing (the gap) */
        for (tooth_position = (long)floor(angle_before_step / 6.0) + 1;
             6.0 * tooth_position <= angle_after_step; tooth_position++) {
            double exact_edge_time_s = sample_time_s + sample_period_s
                * (6.0 * tooth_position - angle_before_step) / (angle_after_step - angle_before_step);
            if (tooth_position % 60 >= 58 || number_of_edges >= MAX_CRANK_EDGES) continue;
            /* first capture tick at or after the edge; -1e-9 keeps an edge
               exactly on a tick from moving one tick on */
            edge_time_s[number_of_edges] =
                ceil(exact_edge_time_s / CAPTURE_TIMER_TICK_S - 1e-9) * CAPTURE_TIMER_TICK_S;
            cam_level_at_edge[number_of_edges] = fmod(6.0 * tooth_position, 720.0) < 180.0;
            number_of_edges++;
        }
    }
    printf("simulated %.1f s, %d samples, %d crank edges, %.0f -> %.0f rpm, "
           "DT_CAP = %.0f us\n", RECORD_LENGTH_S, NUMBER_OF_SAMPLES, number_of_edges,
           START_RPM, END_RPM, CAPTURE_TIMER_TICK_S * 1e6);

    /* ------------- a) angle of every crank edge ---------------------- */
    /* Uses only what an ECU knows: edge time stamps and cam level.
       Edges before the first gap get no angle (not yet synchronised). */
    for (edge = 2; edge < number_of_edges; edge++) {
        double interval_s = edge_time_s[edge] - edge_time_s[edge - 1],
               previous_interval_s = edge_time_s[edge - 1] - edge_time_s[edge - 2];
        if (first_reference_edge < 0) {
            if (interval_s > 2.0 * previous_interval_s) {
                first_reference_edge = edge;
                edge_angle_deg[edge] = cam_level_at_edge[edge] ? 0.0 : 360.0;
            }
        } else {
            /* not wrapped at 720: (b1) never interpolates across a jump */
            edge_angle_deg[edge] = edge_angle_deg[edge - 1]
                                   + (interval_s > 2.0 * previous_interval_s ? 18.0 : 6.0);
            if (interval_s > 2.0 * previous_interval_s && fmod(edge_angle_deg[edge], 360.0) != 0.0)
                printf("warning: gap at unexpected angle %.0f\n", edge_angle_deg[edge]);
        }
    }
    printf("a) first reference edge: #%d at t = %.3f ms, angle %.0f deg, "
           "last edge angle %.0f deg\n", first_reference_edge,
           edge_time_s[first_reference_edge] * 1e3, edge_angle_deg[first_reference_edge],
           edge_angle_deg[number_of_edges - 1]);

    /* ------------- b) resampling onto the angle grid ----------------- */
    {
        int edge_below = first_reference_edge;      /* edge_angle_deg[edge_below] <= grid angle */
        double grid_start_deg = edge_angle_deg[first_reference_edge],
               max_error_deg = 0.0, sum_squared_error = 0.0;
        number_of_grid_points = 0;
        while (number_of_grid_points < MAX_GRID_POINTS) {
            double grid_angle_deg = grid_start_deg + number_of_grid_points * ANGLE_GRID_STEP_DEG,
                   grid_time_s, error_deg;
            if (grid_angle_deg > edge_angle_deg[number_of_edges - 1]) break;   /* no extrapolation */
            /* angle -> time: edge_below only moves forward (one pass in
               total); <= number_of_edges - 2 keeps edge_below + 1 valid */
            while (edge_below < number_of_edges - 2 && edge_angle_deg[edge_below + 1] < grid_angle_deg)
                edge_below++;
            grid_time_s = edge_time_s[edge_below]
                + (edge_time_s[edge_below + 1] - edge_time_s[edge_below])
                  * (grid_angle_deg - edge_angle_deg[edge_below])
                  / (edge_angle_deg[edge_below + 1] - edge_angle_deg[edge_below]);
            if (grid_time_s * SAMPLING_RATE_HZ > NUMBER_OF_SAMPLES - 1) break;
            /* time -> value */
            signal_on_angle_grid[number_of_grid_points] = (float)signal_value_at_time(grid_time_s);
            if (number_of_grid_points % GRID_POINTS_PER_CYCLE == 0)
                cycle_start_time_s[number_of_grid_points / GRID_POINTS_PER_CYCLE] = grid_time_s;
            /* only the position within the 720 deg cycle matters: the grid
               starts at 0 or 360, the truth counts from simulation start */
            error_deg = true_crank_angle_at_time(grid_time_s) - grid_angle_deg;
            error_deg -= 720.0 * floor(error_deg / 720.0 + 0.5);
            if (fabs(error_deg) > max_error_deg) max_error_deg = fabs(error_deg);
            sum_squared_error += error_deg * error_deg;
            number_of_grid_points++;
        }
        printf("b) %d grid points (%.1f deg step), angle error of the grid: "
               "max %.4f deg, rms %.4f deg\n", number_of_grid_points, ANGLE_GRID_STEP_DEG,
               max_error_deg, sqrt(sum_squared_error / number_of_grid_points));
    }

    /* ------------- c) cycle-to-cycle similarity ---------------------- */
    /* Every cycle against cycle 1: on the angle grid, and in the time
       domain with segments of the first cycle's length, each starting
       exactly at its cycle start (perfect sync). */
    number_of_complete_cycles = (number_of_grid_points - 1) / GRID_POINTS_PER_CYCLE;
    {
        static double envelope_first[2 * PLOT_WIDTH_CHARS], envelope_last[2 * PLOT_WIDTH_CHARS];
        int start_of_last_fitting = 0,
            start_of_first = (int)(cycle_start_time_s[0] * SAMPLING_RATE_HZ + 0.5);
        samples_per_first_cycle =
            (int)((cycle_start_time_s[1] - cycle_start_time_s[0]) * SAMPLING_RATE_HZ + 0.5);
        printf("c) %d complete cycles in the angle domain; first cycle lasts %d samples (%.2f ms)\n",
               number_of_complete_cycles, samples_per_first_cycle,
               samples_per_first_cycle / SAMPLING_RATE_HZ * 1e3);
        printf("   cycle   rpm(mean)  samples/cycle  corr(time domain)  corr(angle domain)\n");
        for (cycle = 0; cycle < number_of_complete_cycles; cycle++) {
            int cycle_start_sample = (int)(cycle_start_time_s[cycle] * SAMPLING_RATE_HZ + 0.5);
            double cycle_duration_s = cycle_start_time_s[cycle + 1] - cycle_start_time_s[cycle];
            double corr_time, corr_angle = correlation_float(signal_on_angle_grid,
                signal_on_angle_grid + cycle * GRID_POINTS_PER_CYCLE, GRID_POINTS_PER_CYCLE);
            if (cycle_start_sample + samples_per_first_cycle > NUMBER_OF_SAMPLES) break;
            corr_time = correlation_int16(ion_samples_lsb + start_of_first,
                                          ion_samples_lsb + cycle_start_sample, samples_per_first_cycle);
            start_of_last_fitting = cycle_start_sample;
            /* 720 deg = 2 revolutions -> mean rpm = 120 / duration */
            printf("   %3d     %6.0f      %6.0f         %7.3f            %7.4f\n",
                   cycle + 1, 120.0 / cycle_duration_s, cycle_duration_s * SAMPLING_RATE_HZ,
                   corr_time, corr_angle);
        }
        min_max_envelope_int16_to_volts(envelope_first, ion_samples_lsb + start_of_first,
                                        samples_per_first_cycle);
        min_max_envelope_int16_to_volts(envelope_last, ion_samples_lsb + start_of_last_fitting,
                                        samples_per_first_cycle);
        plot_two_envelopes(envelope_first, envelope_last, 0, samples_per_first_cycle - 1,
                           "time domain: cycle 1 (*) and last fitting cycle (o), samples");
        min_max_envelope_float(envelope_first, signal_on_angle_grid, GRID_POINTS_PER_CYCLE);
        min_max_envelope_float(envelope_last,
                               signal_on_angle_grid + (number_of_complete_cycles - 1) * GRID_POINTS_PER_CYCLE,
                               GRID_POINTS_PER_CYCLE);
        plot_two_envelopes(envelope_first, envelope_last, 0, 720,
                           "angle domain: cycle 1 (*) and last cycle (o), deg");
    }
    free(ion_samples_lsb); free(true_angle_decimated_deg); free(edge_time_s);
    free(edge_angle_deg); free(cam_level_at_edge); free(signal_on_angle_grid);
}

/* The Arduino core calls setup() once, then loop() for ever: a batch
   computation belongs into setup(). */
void setup()
{
    Serial.begin(115200);    /* printf uses the same UART */
    delay(100);              /* let the UART settle, so no line is lost */
    run_simulation_and_analysis();
    printf("\ndone.\n");
}

void loop() {}
