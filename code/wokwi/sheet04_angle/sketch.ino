/*
 * Sheet 4, Exercise 4.4 -- Time domain vs. crank-angle domain
 * (student template -- complete the parts marked TODO)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its results (and ASCII plots) to the Serial Monitor.
 * (engine_signals.h and asciiplot.h in the same folder)
 *
 * The virtual engine accelerates from 1500 to 4500 rpm within 0.5 s.
 *   - the ion-current signal is sampled in the time domain at fs = 50 kHz,
 *   - the rising edges of the 60-2 crank signal are time-stamped by an
 *     "input capture" timer with DT_CAP = 2 us resolution (as in a real
 *     ECU): the stamp is the first timer tick at or after the edge,
 *   - the cam level is latched at every crank edge.
 * The program
 *   a) assigns a crank angle to every crank edge (gap detection + cam),
 *   b) resamples the signal onto an equidistant crank-angle grid
 *      (two linear interpolations: angle -> time via the edges,
 *       time -> signal value via the samples),
 *   c) compares cycle-to-cycle similarity in both domains.
 *
 * RAM: the ESP32 has about 300 KB of heap. The samples are therefore
 * stored as 16-bit integers (0.1 mV per LSB), the resampled signal as
 * float, and the true angle (only used to check the grid) at every 5th
 * sample. The run takes a few seconds in the simulator.
 *   Heap budget: xs 25000 x 2 B = 50 KB, thr 5000 x 8 B = 40 KB,
 *   te/the 2 x 2000 x 8 B = 32 KB, cam_e 2 KB, xa 18000 x 4 B = 72 KB
 *   -> about 196 KB. With double everywhere it would not fit.
 *
 * ---------------------------------------------------------------------
 * Background: the 60-2 crank wheel and input capture
 * ---------------------------------------------------------------------
 * The crank wheel has 60 tooth positions per revolution (6 deg each),
 * two of them are missing (the "gap"). A sensor gives one rising edge
 * per tooth: edge-to-edge 6 deg, across the gap 18 deg. The edge after
 * the gap is the reference mark (tooth 0). One engine cycle = 720 deg =
 * two crank revolutions; the cam signal (HIGH for 0..180 deg) tells
 * which of the two revolutions is running.
 * An ECU does not see angles, only TIMES: an input-capture unit copies a
 * free-running timer into a register at each edge, in hardware, so the
 * time stamp does not depend on interrupt latency. Its resolution is one
 * timer tick (DT_CAP here).
 * The ESP32 (240 MHz, 32-bit int, hardware FPU for float only -- double
 * is emulated in software, hence the "few seconds") only runs the
 * computation here; the "ECU data" come from the engine model.
 *
 * ---------------------------------------------------------------------
 * How the program is organised (top to bottom)
 * ---------------------------------------------------------------------
 *   x_at()              signal value at any time (interpolation)  <- (b2)
 *   true_angle()        ground truth, only to measure the grid error
 *   corr_f(), corr_s()  correlation coefficient (float / int16 data)
 *   minmax_*(), plot2() envelope plots of long sequences
 *   run():
 *     simulation (given)  engine -> samples xs[], edges te[], cam_e[]
 *     a) edge angles      the[] from gap + cam                    <- (a)
 *     b) angle grid       angle -> time (b1) -> value (b2)        <- (b1)
 *     c) comparison       correlation per cycle, two plots
 * Data flow: what an ECU has (time samples + edge time stamps + cam
 * level) -> what we want (signal over crank angle). The true angle is
 * used ONLY to grade the result, never to compute it.
 *
 * ---------------------------------------------------------------------
 * Your tasks (TODO map) -- order: (a), (b2), (b1)
 * ---------------------------------------------------------------------
 *  (a)  run(), block "a)": angle of every edge.  Without (a) the
 *       program stops with "a) TODO: no reference edge found".
 *  (b2) x_at(): linear interpolation between two time samples.
 *  (b1) run(), block "b)": time of a grid angle, interpolated between
 *       the two neighbouring edges. Then run with DT_CAP = 20e-6.
 *  (c)-(e) no code: interpret the table/plots, short calculations.
 */
#include <stdio.h>           /* printf -> Serial Monitor on the ESP32     */
#include <stdlib.h>          /* malloc, free                              */
#include <stdint.h>          /* int16_t                                   */
#include <math.h>            /* floor, ceil, fmod, lround, sqrt           */
#include "engine_signals.h"  /* the virtual engine                        */
#include "asciiplot.h"       /* text plots                                */

/* ---------------- configuration -------------------------------------
   Compile-time constants (#define: no RAM; the compiler substitutes the
   value). All array sizes are fixed here, so that the memory need is
   known before the program runs.                                       */
#define FS        50000.0     /* time-domain sampling rate, Hz          */
#define T_REC     0.5         /* record length, s                       */
#define NS        25000       /* = FS * T_REC                           */
                              /* (integer: used as array size)          */
#define DT_CAP    2e-6        /* resolution of the edge time stamps, s  */
                              /* (part b: change to 20e-6 and rerun)    */
#define RPM0      1500.0      /* start speed                            */
#define RPM1      4500.0      /* end speed                              */
#define DTH       0.5         /* angle grid step, deg                   */
#define NA_CYC    1440        /* grid points per 720 deg cycle          */
                              /* (= 720 / DTH)                          */
#define MAXEDGE   2000        /* max. crank edges (0.5 s: ~1450)        */
#define MAXA      18000       /* max. grid points                       */
                              /* (0.5 s reach ~8600 deg = 17200 points) */
#define MAXCYC    (MAXA / NA_CYC + 1)   /* max. number of cycles        */
                              /* (parentheses: the macro is pasted as   */
                              /*  text, they keep the expression whole) */
#define X_LSB     1e-4        /* V per LSB of the stored samples        */
                              /* (0.1 mV: the ion signal, ~0..1.6 V,    */
                              /*  fits easily into +-32767 LSB)         */
#define TDEC      5           /* true angle stored every TDEC samples   */
                              /* (the angle is smooth: linear           */
                              /*  interpolation between stored values   */
                              /*  is exact enough, 1/5 of the RAM)      */

/* All long arrays are allocated in run() (heap): the static RAM segment
   of the ESP32 is too small for them.                                   */
/* Here only the pointers are defined (4 bytes each). "static" at file
   level: visible only in this file, shared by all functions below.      */
static int16_t *xs;           /* time samples x(n/FS), units of X_LSB   */
static double  *thr;          /* true unwrapped angle at n = 0, TDEC, ... */
static double  *te;           /* edge time stamps                       */
                              /* (s; double: 0.5 s with 2 us steps      */
                              /*  needs more digits than float's 7)     */
static char    *cam_e;        /* cam level at the edge                  */
                              /* (0/1: one byte per edge is enough)     */
static double  *the;          /* assigned (unwrapped) edge angle        */
                              /* (deg; "the" = theta of the edges)      */
static float   *xa;           /* signal on the angle grid               */
                              /* (V; float halves the RAM, its 7 digits */
                              /*  are plenty for a signal value)        */
static double   ta_cyc[MAXCYC + 1];  /* time of every 720 deg grid point */
                              /* (small: a static array is fine)        */

/* signal value (V) at time tq, linear between the two neighbouring
   samples at n/FS and (n+1)/FS                                        */
/* Why interpolation: the grid angles fall at arbitrary times, almost
   never exactly on a sample. Linear interpolation is the simplest
   choice; at 50 kHz the signal changes little between two samples.    */
/* Input:   tq  query time, s (0 .. T_REC)
   Output:  interpolated signal value, V.
   DSP idea: reconstruct a continuous-time signal from its samples, then
   evaluate it at a new instant -- the core of every resampling
   (ideal reconstruction uses sinc interpolation, see Sheet 5).
   Embedded concept: index arithmetic -- the integer part of tq * FS is
   the sample index, the fractional part the interpolation weight; the
   index must be limited, C does not check array bounds.               */
static double x_at(double tq)
{
    /* TODO (b2): u = tq * FS is the position in samples; n = floor(u)
       (limit n to 0 .. NS-2), interpolate linearly between xs[n] and
       xs[n+1] and convert to volts (multiply by X_LSB)
         u - n (0..1) is the fraction of the way from sample n to n+1:
         x = xs[n] + (xs[n+1] - xs[n]) * (u - n).
         The limit keeps xs[n+1] inside the array.                     */
    (void)tq;                             /* silences "unused" warning  */
    return 0.0;                           /* placeholder                */
}

/* true angle at time tq (ground truth, for checking the grid only) */
/* linear interpolation in the decimated truth thr[] (every TDEC-th
   sample), k limited so that thr[k+1] exists                           */
/* Input:   tq  time, s.  Output: true unwrapped crank angle, deg.
   The same interpolation as in x_at(), on the coarser grid TDEC / FS.
   thr[] has (NS-1)/TDEC + 1 entries; k <= (NS-1)/TDEC - 1 keeps k + 1
   a valid index. tq is never negative here, so no lower limit.         */
static double true_angle(double tq)
{
    double u = tq * FS / TDEC;                       /* position in thr[] */
    int k = (int)floor(u);                           /* entry before tq   */
    if (k > (NS - 1) / TDEC - 1) k = (NS - 1) / TDEC - 1;  /* upper limit */
    /* linear between thr[k] and thr[k+1], weight u - k                 */
    return thr[k] + (thr[k + 1] - thr[k]) * (u - k);
}

/* correlation coefficient of two sequences of length n */
/* Pearson: covariance / (std a * std b); 1 = same shape (independent of
   offset and gain). Two versions because the data come as float (angle
   grid) and as int16 (time samples) -- C has no templates.            */
/* Inputs:  a, b  the two sequences (read only), n  their length.
   Output:  r in -1 .. 1 (1: identical shape, 0: unrelated,
            -1: inverted).
   Two passes over the data: first the means, then the sums of the
   centred products. (The one-pass formula sum ab - n ma mb subtracts
   large, nearly equal numbers and loses digits.) The 1/n factors of
   covariance and variances cancel, so plain sums suffice.             */
static double corr_f(const float *a, const float *b, int n)
{
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;  /* sums in double */
    int i;
    for (i = 0; i < n; i++) { ma += a[i]; mb += b[i]; }   /* means       */
    ma /= n; mb /= n;                                     /* sum -> mean */
    for (i = 0; i < n; i++) {
        sab += (a[i] - ma) * (b[i] - mb);                 /* covariance  */
        saa += (a[i] - ma) * (a[i] - ma);                 /* variances   */
        sbb += (b[i] - mb) * (b[i] - mb);
    }
    return sab / sqrt(saa * sbb);         /* cov / (std a * std b)       */
}
/* the same for int16 data (the stored time samples; the LSB scale
   X_LSB cancels in the coefficient, no conversion to volts needed)   */
static double corr_s(const int16_t *a, const int16_t *b, int n)
{
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;  /* sums in double */
    int i;
    for (i = 0; i < n; i++) { ma += a[i]; mb += b[i]; }   /* means       */
    ma /= n; mb /= n;                                     /* sum -> mean */
    for (i = 0; i < n; i++) {
        /* a[i] - ma: the int16 value is converted to double first      */
        sab += (a[i] - ma) * (b[i] - mb);                 /* covariance  */
        saa += (a[i] - ma) * (a[i] - ma);                 /* variances   */
        sbb += (b[i] - mb) * (b[i] - mb);
    }
    return sab / sqrt(saa * sbb);         /* cov / (std a * std b)       */
}

/* min and max of every plot column (2 values per column), so that the
   plot of a long sequence needs only a short double array             */
/* (a cycle has ~1000-2000 values, the plot 72 columns: plotting the
   min/max envelope keeps short peaks visible, plain decimation would
   miss them)                                                           */
/* Inputs:  s  sequence of n values (float: angle grid, int16: samples)
   Output:  d[0 .. 2*PW-1] = min, max of column 0, min, max of column 1,
            ... (as double, int16 data converted to volts).
   Column c covers the samples i0 .. i1-1 with i0 = c n / PW (integer
   division, computed in long so that c * n cannot overflow on a
   platform with 16-bit int).                                          */
#define PW 72                 /* plot width in characters               */
static void minmax_f(double *d, const float *s, int n)
{
    int c, i;                                     /* column, sample      */
    for (c = 0; c < PW; c++) {                    /* column c covers ... */
        int i0 = (int)((long)c * n / PW), i1 = (int)((long)(c + 1) * n / PW);
        double mn = s[i0], mx = s[i0];            /* ... samples i0..i1-1 */
        /* scan the rest of the column for smaller / larger values       */
        for (i = i0 + 1; i < i1; i++) { if (s[i] < mn) mn = s[i]; if (s[i] > mx) mx = s[i]; }
        d[2 * c] = mn; d[2 * c + 1] = mx;         /* store the pair      */
    }
}
/* the same for the int16 time samples, result converted to volts      */
static void minmax_s(double *d, const int16_t *s, int n)
{
    int c, i;                                     /* column, sample      */
    for (c = 0; c < PW; c++) {
        int i0 = (int)((long)c * n / PW), i1 = (int)((long)(c + 1) * n / PW);
        double mn = s[i0], mx = s[i0];            /* start: 1st sample   */
        for (i = i0 + 1; i < i1; i++) { if (s[i] < mn) mn = s[i]; if (s[i] > mx) mx = s[i]; }
        d[2 * c] = mn * X_LSB; d[2 * c + 1] = mx * X_LSB;   /* in volts */
    }
}

/* two curves of 2*PW min/max values, x axis labelled x0 .. x1 */
/* Uses the low-level asciiplot API (clear / curve / print) to draw both
   curves into one canvas with a common y range.                        */
/* Inputs:  y1, y2  the two min/max envelopes (2*PW values each)
            x0, x1  labels of the left/right end of the x axis
            title   text printed above the plot.
   Common y range: both curves must use the same scale, otherwise their
   shapes could not be compared. ap_curve() draws a vertical segment
   from min to max in every column -> the envelope.                     */
static void plot2(const double *y1, const double *y2, double x0, double x1,
                  const char *title)
{
    static char cv[200 * 80];                     /* character canvas     */
                              /* (16 KB: static, because the stack of   */
                              /*  the Arduino task has only 8 KB)       */
    double lo1, hi1, lo2, hi2;                    /* y ranges             */
    ap_size(PW, 20);                              /* 72 x 20 characters   */
    ap_range(y1, 2 * PW, &lo1, &hi1);             /* y range of each ...  */
    ap_range(y2, 2 * PW, &lo2, &hi2);             /* (&: ap_range writes  */
                                                  /*  its results there)  */
    if (lo2 < lo1) lo1 = lo2;                     /* ... and the union    */
    if (hi2 > hi1) hi1 = hi2;
    ap_clear(cv, lo1, hi1);                       /* blank canvas         */
    ap_curve(cv, y1, 2 * PW, lo1, hi1, '*');      /* curve 1 as '*'       */
    ap_curve(cv, y2, 2 * PW, lo1, hi1, 'o');      /* curve 2 as 'o' (on   */
                                                  /*  top where they meet)*/
    ap_print(cv, lo1, hi1, x0, x1, title);        /* axes + canvas out    */
}

/* ---- run(): simulation and parts a) .. c) ---------------------------------- */
/* Purpose: allocate the arrays, simulate the measurement, then a) edge
   angles, b) resampling onto the angle grid, c) comparison of the two
   domains; prints all results.
   Local variables are declared at the top of the function (classic C
   style); the comment below says what each one counts.                 */
static void run(void)
{
    es_engine_t e;                         /* the virtual engine          */
                                           /* (a struct: speed, angle,    */
                                           /*  model parameters, RNG)     */
    int n, k, ne = 0, kref = -1, na, c, ncyc, L;
                    /* ne: # edges, kref: first reference edge (-1: none),
                       na: # grid points, ncyc: # cycles, L: segment length */
                    /* n: sample index, k: edge index, c: cycle index    */
    double unwrap = 0.0, dt = 1.0 / FS;    /* angle offset, sample period */
                    /* unwrap: 720 deg times the number of completed
                       cycles; the model angle e.theta restarts at 0
                       every 720 deg, unwrap + e.theta keeps growing     */

    /* heap allocation: malloc(bytes) returns a pointer or NULL. The cast
       is needed because the .ino file is compiled as C++.               */
    xs    = (int16_t *)malloc(NS * sizeof(int16_t));
    thr   = (double *)malloc(((NS - 1) / TDEC + 1) * sizeof(double));
                                           /* n = 0, 5, ..., 24995       */
    te    = (double *)malloc(MAXEDGE * sizeof(double));
    the   = (double *)malloc(MAXEDGE * sizeof(double));
    cam_e = (char *)malloc(MAXEDGE);       /* sizeof(char) = 1           */
    xa    = (float *)malloc(MAXA * sizeof(float));
    /* if any allocation failed: stop (writing through a NULL pointer
       would crash the ESP32)                                            */
    if (!xs || !thr || !te || !the || !cam_e || !xa) {
        printf("out of memory\n");
        return;
    }

    /* ------------- simulation (given) -------------------------------- */
    /* Produces what an ECU would record: time samples of the ion current,
       time stamps of the crank edges and the cam level at each edge.    */
    /* One pass of the loop = one sample period dt = 20 us:
         1. sample the ion signal at t = n dt (and store the true angle),
         2. set the engine speed of the ramp and advance the engine by dt,
         3. find all crank edges inside this step and time-stamp them.  */
    es_init(&e, RPM0, 7u);              /* start speed, fixed seed        */
                                        /* (&e: es_init fills the struct */
                                        /*  e through its address)       */
    e.knock_prob = 0.0;                 /* no knock: deterministic shape  */
                                        /* (every cycle has the same ion */
                                        /*  shape -> the correlation in  */
                                        /*  c) tests only the domain)    */
    for (n = 0; n < NS; n++) {
        double t = n * dt, th0, th1;    /* time of sample n; angle before */
                                        /* and after this step (unwrapped)*/
        long m;                         /* tooth position counter         */
        /* 1. sample: model value in V -> integer units of 0.1 mV;
           lround() rounds to the nearest integer (a cast would truncate) */
        xs[n] = (int16_t)lround(es_ion(&e) / X_LSB);   /* sample at n/FS */
        if (n % TDEC == 0) thr[n / TDEC] = unwrap + e.theta;  /* truth   */
        /* advance to the next sample instant; the speed is constant
           within one step, so the angle grows linearly                  */
        /* 2. linear speed ramp RPM0 -> RPM1 over T_REC                  */
        e.rpm = RPM0 + (RPM1 - RPM0) * t / T_REC;           /* speed ramp */
        th0 = unwrap + e.theta;         /* angle at the start of the step */
        es_advance(&e, dt);             /* engine model: t += dt, angle +=*/
                                        /* omega dt (wraps at 720)       */
        /* the model angle restarted at 0: unwrap by one cycle            */
        if (unwrap + e.theta < th0) unwrap += 720.0;  /* theta wrapped at 720 */
        th1 = unwrap + e.theta;         /* angle at the end of the step   */
        /* rising crank edges at 6 deg * m (teeth 0..57 of every turn)
           in (th0, th1]: exact time, then the input-capture time stamp  */
        /* 3. m runs over all multiples of 6 deg in (th0, th1]: usually
           none or one (at 4500 rpm the engine turns 0.54 deg per step).
           m counts tooth positions over the unwrapped angle, so m % 60
           is the position within the revolution (0..59).                */
        for (m = (long)floor(th0 / 6.0) + 1; 6.0 * m <= th1; m++) {
            /* exact edge time: linear interpolation inside the step     */
            double tedge = t + dt * (6.0 * m - th0) / (th1 - th0);  /* exact */
            /* positions 58, 59 have no tooth -> no edge (this creates the
               gap); MAXEDGE protects the arrays against overflow        */
            if (m % 60 >= 58 || ne >= MAXEDGE) continue;  /* missing teeth */
            /* first capture tick at or after the edge; -1e-9 keeps an
               edge that lies exactly on a tick from moving one tick on  */
            /* (ceil(tedge / DT_CAP) = number of the next tick; times
               DT_CAP gives back seconds -- the quantised time stamp)    */
            te[ne]    = ceil(tedge / DT_CAP - 1e-9) * DT_CAP;
            /* cam level at this edge: HIGH for 0..180 deg of the cycle  */
            cam_e[ne] = fmod(6.0 * m, 720.0) < 180.0;   /* es_cam() level */
            ne++;                       /* one more edge recorded         */
        }
    }
    /* summary of the simulated measurement (%.1f: 1 decimal, %d: int,
       DT_CAP * 1e6: the resolution in us)                               */
    printf("simulated %.1f s, %d samples, %d crank edges, %.0f -> %.0f rpm, "
           "DT_CAP = %.0f us\n", T_REC, NS, ne, RPM0, RPM1, DT_CAP * 1e6);

    /* ------------- a) angle of every crank edge ---------------------- */
    /* gap: edge-to-edge time > 2 x previous one (nominal ratio 3).
       The first edge after the gap is tooth 0 (0 or 360 deg, cam decides). */
    /* Why the cam: the crank turns twice per engine cycle (720 deg); the
       crank wheel alone cannot tell the two turns apart. The cam turns
       once per cycle and is HIGH for 0..180 deg -> it resolves 0 vs 360. */
    /* Input: te[0..ne-1], cam_e[0..ne-1] (what the ECU knows).
       Output: the[kref..ne-1] (edge angles, deg), kref.
       This is the "synchronisation" every ECU performs after start-up:
       until the first gap the angle is unknown.                         */
    /* TODO (a): for k = 2 .. ne-1 compute the edge-to-edge times
         d1 = te[k] - te[k-1], d0 = te[k-1] - te[k-2].
       - before the first gap: wait for d1 > 2*d0; this edge (tooth 0) gets
         the angle 0 deg if cam_e[k] == 1, else 360 deg; store kref = k
       - afterwards: the[k] = the[k-1] + 6 deg (normal tooth) or
         + 18 deg (gap, d1 > 2*d0)
           Edges before kref get no angle (the[] stays undefined there,
           the rest of the program starts at kref).
           The angle is NOT wrapped at 720 ("unwrapped"): it keeps
           growing, so interpolation in (b1) never crosses a jump.
           Ratio test instead of a fixed time: works at every speed.
           Optional check: after a gap, the[k] must be a multiple of 360. */
    (void)k;                          /* silences "unused" until done     */
    /* kref still -1: no reference found -> nothing can be resampled     */
    if (kref < 0) {                   /* (a) not done: nothing to resample */
        printf("a) TODO: no reference edge found -- complete part (a)\n");
        return;
    }
    /* te[kref] * 1e3: time in ms; the[ne-1]: angle of the last edge     */
    printf("a) first reference edge: #%d at t = %.3f ms, angle %.0f deg, "
           "last edge angle %.0f deg\n", kref, te[kref] * 1e3, the[kref], the[ne - 1]);

    /* ------------- b) resampling onto the angle grid ----------------- */
    /* Grid theta_m = theta_0 + m * DTH, starting at the reference edge.
       For each grid angle: angle -> time (b1), time -> value (b2), and
       the grid error against the true angle (grading only).             */
    /* Input: the[], te[], xs[]. Output: xa[0..na-1] (signal over angle),
       ta_cyc[] (start time of every cycle), the grid error.
       The braces { } open a block: its variables (ke, th0, ...) exist
       only inside it.                                                   */
    {
        int ke = kref;                 /* edge index: the[ke] <= th        */
        double th0 = the[kref], emax = 0.0, erms = 0.0;
                                       /* grid start, max and sum of the  */
                                       /* squared angle error             */
        na = 0;                        /* number of grid points so far    */
        while (na < MAXA) {            /* (MAXA: end of the array xa[])   */
            double th = th0 + na * DTH, tq, err;     /* grid angle         */
                                       /* tq: its time, err: its error    */
            /* stop when th lies beyond the last edge: no edge pair left
               to interpolate between (no extrapolation)                 */
            if (th > the[ne - 1]) break;             /* beyond last edge   */
            /* TODO (b1): angle -> time. Advance ke until the[ke+1] >= th,
               then interpolate linearly between (the[ke], te[ke]) and
               (the[ke+1], te[ke+1]).
                 ke only moves forward (the grid angles increase), so the
                 whole search costs one pass over the edges. Keep
                 ke <= ne - 2, so that te[ke+1] exists.
                 tq = te[ke] + (te[ke+1] - te[ke]) * (th - the[ke])
                                                   / (the[ke+1] - the[ke])
                 Why linear: between two edges (6 deg) the speed is
                 almost constant, so the angle grows almost linearly.  */
            tq = te[kref] + na * 1e-5;        /* placeholder, replace     */
            (void)ke;
            /* the signal record ends at sample NS-1: stop there         */
            if (tq * FS > NS - 1) break;             /* beyond last sample */
            /* time -> value: linear between two signal samples (b2)  */
            xa[na] = (float)x_at(tq);
            /* every NA_CYC-th grid point (every 720 deg) starts a new
               cycle: remember its time for part c)                      */
            if (na % NA_CYC == 0) ta_cyc[na / NA_CYC] = tq;  /* cycle start */
            /* angle error of the grid point: true angle at tq - th,
               modulo 720 deg (the cam fixes the phase in the cycle)     */
            err = true_angle(tq) - th;
            /* subtract the nearest multiple of 720 deg: the grid starts
               at 0 or 360 deg, the true angle counts from the start of
               the simulation -- only the position within the cycle
               matters                                                   */
            err -= 720.0 * floor(err / 720.0 + 0.5);  /* to -360 .. 360    */
            if (fabs(err) > emax) emax = fabs(err);   /* max error         */
            erms += err * err;                        /* for the rms       */
            na++;                                     /* next grid point   */
        }
        /* rms = sqrt(mean of the squared errors)                        */
        printf("b) %d grid points (%.1f deg step), angle error of the grid: "
               "max %.4f deg, rms %.4f deg\n", na, DTH, emax, sqrt(erms / na));
    }

    /* ------------- c) cycle-to-cycle similarity ---------------------- */
    /* Every cycle is compared with cycle 1 by the correlation
       coefficient, (i) on the angle grid: 1440 points from 720 deg x c
       on, (ii) in the time domain: L samples from the start time of
       cycle c on. Then both domains are plotted for the first and the
       last cycle.                                                       */
    ncyc = (na - 1) / NA_CYC;          /* complete cycles on the grid */
                                       /* (integer division: a partial  */
                                       /*  last cycle is not counted)   */
    /* time domain: segments of fixed length L (= first cycle, in samples)
       that start exactly at the beginning of each cycle (perfect sync!).
       The only difference between the segments is the engine speed.     */
    {
        static double p1[2 * PW], p2[2 * PW];        /* plot data          */
                                       /* (min/max envelopes for plot2)  */
        /* (int)(x + 0.5): round a positive time * FS to a sample index  */
        int nlast = 0, n0 = (int)(ta_cyc[0] * FS + 0.5);  /* cycle 1 start */
        L = (int)((ta_cyc[1] - ta_cyc[0]) * FS + 0.5);    /* its length    */
        printf("c) %d complete cycles in the angle domain; first cycle lasts %d samples (%.2f ms)\n",
               ncyc, L, L / FS * 1e3);
        printf("   cycle   rpm(mean)  samples/cycle  corr(time domain)  corr(angle domain)\n");
        for (c = 0; c < ncyc; c++) {
            int nc = (int)(ta_cyc[c] * FS + 0.5);    /* start sample of c  */
            double dur = ta_cyc[c + 1] - ta_cyc[c];  /* cycle duration, s  */
            /* angle domain: cycle c against cycle 1, 1440 points each    */
            /* (xa + c * NA_CYC: pointer to the first grid point of
               cycle c -- no copy needed)                                 */
            double rt, ra = corr_f(xa, xa + c * NA_CYC, NA_CYC);
            /* the last cycles may end before L more samples exist       */
            if (nc + L > NS) break;          /* time segment would not fit */
            rt = corr_s(xs + n0, xs + nc, L);        /* time domain        */
            nlast = nc;                      /* last cycle that fitted    */
            /* 720 deg = 2 revolutions in dur s -> mean rpm = 120 / dur  */
            /* (dur * FS = number of samples this cycle really lasted)   */
            printf("   %3d     %6.0f      %6.0f         %7.3f            %7.4f\n",
                   c + 1, 120.0 / dur, dur * FS, rt, ra);
        }
        /* plots: first and last complete cycle in both domains */
        /* time domain: L samples each, x axis in samples               */
        minmax_s(p1, xs + n0, L);
        minmax_s(p2, xs + nlast, L);
        plot2(p1, p2, 0, L - 1,
              "time domain: cycle 1 (*) and last fitting cycle (o), samples");
        /* angle domain: 1440 grid points each, x axis 0 .. 720 deg     */
        minmax_f(p1, xa, NA_CYC);
        minmax_f(p2, xa + (ncyc - 1) * NA_CYC, NA_CYC);
        plot2(p1, p2, 0, 720,
              "angle domain: cycle 1 (*) and last cycle (o), deg");
    }
    /* give all heap blocks back                                         */
    free(xs); free(thr); free(te); free(the); free(cam_e); free(xa);
}

/* ---- Arduino entry points: the program runs ONCE in setup() ------------ */
/* The Arduino core calls setup() once after reset and then loop() for
   ever. A batch computation like this one belongs into setup().         */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
                             /* (UART0, 115200 baud; printf uses it too)  */
    delay(100);              /* let the UART settle                       */
                             /* (so the first lines are not lost)         */
    run();                   /* simulation and parts a) .. c)             */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
                             /* (must exist: the Arduino core calls it)   */
