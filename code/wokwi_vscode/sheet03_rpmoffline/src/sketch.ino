/*
 * Sheet 3, Exercise 3.3 a) -- smoothing the per-tooth engine speed,
 * offline prediction (student template)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its results (and ASCII plots) to the Serial Monitor.
 * (engine_signals.h and asciiplot.h in the same folder)
 *
 * The rising crank edges of the virtual engine are time-stamped with
 * 0.5 us resolution (Timer1 of the Uno, as in Exercise 1.3). From the
 * tooth periods a per-tooth speed sequence r[k] is formed (three ways
 * of handling the gap) and smoothed with
 *   - a moving average over N samples        (FIR, LTI)
 *   - an exponential smoother, alpha         (IIR, LTI)
 * Scenarios: constant speed, speed step, speed ramp, and the design
 * case of (e): 5000 rpm/s through 1000 rpm -- MA/EMA in the tooth domain,
 * MA with an LTI lag compensation, and the segment-time speed of an ECU
 * with a prediction in the time domain.
 *
 * The sample arrays are float to fit into the RAM of the ESP32; sums
 * and statistics are computed in double. The whole run takes a while
 * in the simulator (about 5 simulated seconds of engine time).
 *
 * ---------------------------------------------------------------------
 * Why "offline": the same processing as the real-time sketch
 * sheet03_rpmfilter, but with a simulated engine whose TRUE speed is
 * known (rt[]). So every filter output can be compared with the truth
 * in numbers -- the prediction for what you will see in real time.
 * ---------------------------------------------------------------------
 * How the program is organised (top to bottom)
 * ---------------------------------------------------------------------
 *   profile()          true speed over time for the 4 scenarios
 *   make_speed()       engine -> edges -> r[k], rt[k], isgap[k]   <- (a)
 *   moving_average()   MA_N, running sum                          <- (a)
 *   exp_smoother()     EMA                                        <- (a)
 *   lag_compensate()   (e) ready: 1.5 y[k] - 0.5 y[k-N]
 *   segment_speed()    (e) speed from the time of N teeth         <- (e)
 *   predict()          (e) extrapolation by half a segment        <- (e)
 *   plot2f(), stat_*() evaluation: statistics against the truth rt[]
 *   run()              the scenarios (b) const, (c) step, (d) ramp, (e)
 *
 * Note on the labels: the printed blocks (b), (c), (d), (e) are the
 * scenarios; in the exercise sheet, 3.3 a) asks for (b)-(d) and 3.3 d)
 * for (e). The TODO letters below refer to these program parts.
 * ---------------------------------------------------------------------
 * Your tasks (TODO map)
 * ---------------------------------------------------------------------
 *  (a) make_speed(): per-tooth speed v from T, gap handling.
 *  (b) moving_average() and exp_smoother().
 *      -> now the printouts (b) const, (c) step, (d) ramp are meaningful
 *         (Ex. 3.3 a).
 *  (e) segment_speed() and predict() -> design table (Ex. 3.3 d).
 *  Until a TODO is done the program runs, but prints zeros / raw data.
 */
#include <stdio.h>           /* printf -> Serial Monitor, sprintf          */
#include <stdlib.h>          /* malloc                                     */
#include <math.h>            /* fmod, floor, fabs, sqrt                    */
#include "engine_signals.h"  /* the virtual engine (same model as the chip) */
#include "asciiplot.h"       /* text plots                                 */

#define TICK   0.5e-6        /* s, timer resolution                         */
#define MAXS   6000          /* max. number of speed samples                */
#define GAP_NAIVE  0         /* gap period used like a normal tooth period  */
#define GAP_ONE    1         /* one sample 3/T_gap                          */
#define GAP_THREE  2         /* three samples 3/T_gap (one per 6 deg)       */

/* MAXS samples each, allocated in run(): together ~100 KB, more than the
   static RAM segment of the ESP32 holds, but fine on the heap          */
static float  *r, *rt, *yma, *yema;  /* raw speed, TRUE speed, two outputs */
static char   *isgap;                /* 1 = sample comes from the gap      */

/* ---- speed profiles ------------------------------------------------ */
/* The "driver": true mean speed (rpm) at time t for each scenario.
   make_speed() sets the engine to this speed in every simulation step;
   the engine model adds the 2nd-order ripple of +-1 % itself.          */
static double profile(int scen, double t)
{
    switch (scen) {
    case 1:  return t < 0.505 ? 3000.0 : 5000.0;  /* step at 90 deg */
    case 2:  if (t < 0.2) return 2000.0;                        /* ramp */
             if (t < 1.2) return 2000.0 + 3000.0 * (t - 0.2);   /* 3000/s */
             return 5000.0;
    case 3:  if (t < 0.2) return 400.0;           /* (e) 5000 rpm/s ramp */
             return 400.0 + 5000.0 * (t - 0.2);
    default: return 3000.0;                                     /* const */
    }
}

/* simulate the crank edges and build the per-tooth speed sequence r[]
   (rpm), the true mean speed rt[] and the gap marker isgap[];
   returns the number of samples                                        */
/* Why so elaborate: the edges must be exact in TIME, as on the real
   wheel. The engine is advanced in steps of 10 us; when a tooth edge
   lies inside a step, its time is interpolated linearly and then
   rounded down to the 0.5 us timer grid -- the same quantisation as
   Timer1 on the Uno. After that, the code is the ISR + loop() of the
   real-time sketch: period, gap test, sync on the first gap.           */
static int make_speed(int scen, double tend, int gap_mode)
{
    es_engine_t e;                         /* the virtual engine          */
    double dt = 1e-5, th_prev, t_prev;     /* 10 us step, previous state  */
    long stamp, last = -1, T, Tprev = 0;   /* time stamps/periods in ticks */
    int ns = 0, synced = 0;                /* # samples, sync flag        */
    es_init(&e, profile(scen, 0.0), 99u);  /* start speed, fixed seed     */
    while (e.t < tend && ns < MAXS - 3) {  /* -3: room for 3 gap samples  */
        double a, b, edge;
        int k;
        e.rpm = profile(scen, e.t);        /* the driver sets the speed   */
        th_prev = e.theta; t_prev = e.t;   /* state before the step       */
        es_advance(&e, dt);                /* crank angle moves on        */
        /* angle interval of this step within one revolution [a, b]:
           the wheel repeats every 360 deg; theta wraps at 720 deg, then
           the difference is negative -> add 720 to undo the wrap         */
        a = fmod(th_prev, 360.0); b = a + (e.theta - th_prev);
        if (b < a) b += 720.0;
        k = (int)floor(a / 6.0) + 1;       /* next tooth after a          */
        edge = 6.0 * k;                    /* its rising edge at 6k deg   */
        /* no edge in this step, or it belongs to the missing teeth 58, 59 */
        if (edge > b || (k % 60) >= 58) continue;          /* no rising edge */
        /* time of the edge: linear interpolation inside the step,
           then floor to timer ticks (like reading TCNT1)                 */
        stamp = (long)floor((t_prev + dt * (edge - a) / (b - a)) / TICK);
        if (last >= 0) {                   /* need two edges for a period */
            int gap, rep = 1, i;
            double v;
            T = stamp - last;              /* tooth period in ticks       */
            gap = Tprev > 0 && T > 2 * Tprev;  /* same gap test as the ISR */
            Tprev = T;
            if (gap) synced = 1;           /* start at the first gap      */
            if (synced) {
                /* ---- (a) per-tooth speed, gap handling ---------------- */
                /* TODO (a): v = speed in rpm from the period T (in ticks of
                   TICK seconds). For the gap (gap == 1):
                     GAP_NAIVE: use v unchanged
                     GAP_ONE:   correct v for the 18 deg gap, one sample
                     GAP_THREE: corrected v, repeated rep = 3 times
                       Speed: 6 deg = 1/60 rev, so rpm = 1 / T[s] for the
                       60-tooth wheel (Ex. 2.1 c); T[s] = T * TICK.
                       Gap: spans 3 teeth, its 1/T is 3x too small.
                       Why 3 samples (GAP_THREE): then every sample stands
                       for exactly 6 deg, as for a normal tooth. What
                       this means for the filters is question 3.3 c).    */
                v = 0.0;                   /* placeholder: speed 0        */
                (void)gap_mode;            /* silences "unused" warning   */
                for (i = 0; i < rep; i++) {      /* store the sample(s)   */
                    r[ns] = v; rt[ns] = e.rpm; isgap[ns] = gap; ns++;
                }
            }
        }
        last = stamp;                      /* reference for the next edge */
    }
    return ns;
}

/* ---- (b) filters ------------------------------------------------------ */
/* Offline versions (whole array in, whole array out). Both are
   pre-loaded with x[0]: the filter behaves as if the engine had always
   run at the first speed -- no artificial start-up from 0 rpm, which
   would spoil the statistics.                                          */
/* moving average over N samples, running sum; the first N-1 outputs
   use the first sample as "history" (filter pre-loaded, no start-up)  */
static void moving_average(const float *x, int n, int N, float *y)
{
    int k;
    (void)N;                               /* silences "unused" warning   */
    /* TODO (b): y[k] = mean of x[k-N+1..k] with a running sum (add the
       newest, subtract the oldest sample); use x[0] for indices < 0.
         Start the sum (a double) with N * x[0] = the pre-loaded history;
         per k: add x[k], subtract x[k-N] (or x[0] while k < N).
         Double for the sum: thousands of float additions/subtractions
         would accumulate rounding errors.
         Check: (b) const, gap x3: MA30 has a much smaller std than raw. */
    for (k = 0; k < n; k++) y[k] = x[k];   /* placeholder: no smoothing   */
}

/* exponential smoother y[k] = y[k-1] + alpha (x[k] - y[k-1]),
   pre-loaded with x[0]                                                 */
static void exp_smoother(const float *x, int n, double alpha, float *y)
{
    int k;
    (void)alpha;                           /* silences "unused" warning   */
    /* TODO (b): y[k] = y[k-1] + alpha (x[k] - y[k-1]), start with x[0]
         State in a local double, initialised with x[0].                 */
    for (k = 0; k < n; k++) y[k] = x[k];   /* placeholder: no smoothing   */
}

/* (e) lag compensation of an MA_N in a ramp: the MA lags (N-1)/2 samples
   plus half a sample (1/T_k is the mean speed over the tooth), N/2 in
   total. The slope is estimated from the MA output itself,
   (y[k] - y[k-N]) / N per sample, so
     y_c[k] = y[k] + N/2 * (y[k] - y[k-N]) / N = 1.5 y[k] - 0.5 y[k-N]
   -- again an FIR filter (LTI), with the same zeros of the ripple.     */
/* (ready -- no TODO; it is the "obvious" LTI fix that (e) puts to test) */
static void lag_compensate(const float *y, int n, int N, float *yc)
{
    int k;
    for (k = 0; k < n; k++)                /* first N: no y[k-N] yet      */
        yc[k] = k >= N ? 1.5f * y[k] - 0.5f * y[k - N] : y[k];
}

/* (e) segment speed: N tooth samples (N = 30: 180 deg) measured as ONE
   time interval, n_seg[k] = N / T_seg[k] with T_seg[k] = sum of the
   last N sample durations (one sample of r rpm lasts 1/r s, a gap
   sample Tgap/3) -- the MA in the period domain                       */
/* Why this is different from MA30: the MA averages SPEEDS (1/T), the
   segment speed averages TIMES and inverts once. That is the physically
   correct mean speed over 180 deg (see Ex. 2.1 c: the mean of 1/T is
   not 1/mean of T) -- and exactly what an ECU measures.                */
static void segment_speed(const float *x, int n, int N, float *nseg)
{
    int k;
    /* TODO (e): running sum T of the sample durations 1/x[k] over the last
       N samples (use x[0] for indices < 0, as in moving_average), then
       nseg[k] = N / T
         Same structure as moving_average(), but the running sum is over
         1/x (seconds per sample, because rpm = 1/T[s] per tooth) and the
         output is N / sum instead of sum / N. Use double for T.         */
    (void)N;                               /* silences "unused" warning   */
    for (k = 0; k < n; k++) nseg[k] = x[k];  /* placeholder: raw speed    */
}

/* (e) prediction: n_seg[k] is the mean speed over the last T_seg, i.e.
   (for a ramp in time) the speed at the middle of the segment, T_seg/2
   ago. Acceleration from two adjacent segments, whose middles are
   (T_seg[k] + T_seg[k-N]) / 2 apart:
     dn/dt = (n_seg[k] - n_seg[k-N]) / ((T_seg[k] + T_seg[k-N]) / 2)
     n_hat = n_seg[k] + dn/dt * T_seg[k] / 2                           */
/* Note: this extrapolates in TIME (seconds), while lag_compensate()
   works in tooth samples. Compare their rows in the design table --
   explaining the difference is a question of Ex. 3.3 d).               */
static void predict(const float *nseg, int n, int N, float *y)
{
    int k;
    /* TODO (e): for k >= N: T_seg[k] = N / nseg[k], acceleration dn/dt and
       prediction n_hat as described above; for k < N: y[k] = nseg[k]
         T_seg in seconds (nseg in rpm = rev/min, but per tooth
         1/rpm s -- the same convention as above, so T_seg = N / nseg).
         Use doubles for the intermediate values.                        */
    (void)N;                               /* silences "unused" warning   */
    for (k = 0; k < n; k++) y[k] = nseg[k];  /* placeholder: no prediction */
}

/* ASCII plot of two float sequences (asciiplot.h expects double) */
/* (copies at most 200 samples into static double arrays)              */
static void plot2f(const float *a, const float *b, int n, const char *title)
{
    static double da[200], db[200];
    int i;
    if (n > 200) n = 200;                  /* clip to the buffer size     */
    for (i = 0; i < n; i++) { da[i] = a[i]; db[i] = b[i]; }
    ap_plot2(da, db, n, title);
}

/* ---- evaluation ------------------------------------------------------ */
/* constant speed: mean, standard deviation, min, max of y -- how well
   does the filter suppress ripple and quantisation noise? The first 200
   samples are skipped (filter start-up, sync).                        */
static void stat_const(const char *name, const float *y, int n)
{
    double m = 0, s2 = 0, mn = 1e9, mx = -1e9;     /* mean, sum sq, min, max */
    int k, cnt = 0;
    for (k = 200; k < n; k++) {                     /* skip settling */
        m += y[k]; cnt++;
        if (y[k] < mn) mn = y[k];
        if (y[k] > mx) mx = y[k];
    }
    m /= cnt;
    for (k = 200; k < n; k++) s2 += (y[k] - m) * (y[k] - m);   /* in double */
    printf("  %-10s mean %7.1f  std %6.2f  min %7.1f  max %7.1f\n", name, m,
           sqrt(s2 / cnt), mn, mx);
}

/* step 3000 -> 5000: k0 = first sample at the new true speed; then the
   first samples where y passes 4000 (50 %) and 4800 (90 %)            */
static void stat_step(const char *name, const float *y, int n)
{
    int k0, k, k50 = -1, k90 = -1;
    for (k0 = 0; k0 < n && rt[k0] < 4000.0; k0++) {}   /* first sample at 5000 */
    for (k = k0; k < n; k++) {
        if (k50 < 0 && y[k] >= 4000.0) k50 = k;
        if (k90 < 0 && y[k] >= 4800.0) { k90 = k; break; }
    }
    printf("  %-10s 50%% after %3d samples, 90%% after %3d samples\n", name,
           k50 - k0, k90 - k0);
}

/* ramp: mean error rt - y in the middle of the ramp (3000..4000 rpm),
   in rpm, converted to samples (/ slope) and to ms (1 sample = 1/rpm s) */
static void stat_ramp(const char *name, const float *y, int n)
{
    double err = 0.0, slope = 0.0, rpm = 0.0;
    int k, cnt = 0, k0 = -1, k1 = -1;
    for (k = 0; k < n; k++) {                         /* middle of the ramp */
        if (k0 < 0 && rt[k] > 3000.0) k0 = k;
        if (k1 < 0 && rt[k] > 4000.0) k1 = k;
    }
    for (k = k0; k < k1; k++) { err += rt[k] - y[k]; rpm += rt[k]; cnt++; }
    err /= cnt; rpm /= cnt;                           /* means            */
    slope = (rt[k1] - rt[k0]) / (k1 - k0);            /* rpm per sample */
    printf("  %-10s lag error %6.1f rpm = %5.2f samples = %5.2f ms at %4.0f rpm\n",
           name, err, err / slope, err / slope * 1e3 / rpm,   /* 1 sample = 1/rpm s */
           rpm);
}

/* (e) relative error y - rt in a window rt = 925..1075 rpm (= 30 samples,
   one ripple period): mean (lag) and max. |error|                       */
/* "ok" if the requirement of the design task (< 0.5 %) is met           */
static void stat_design(const char *name, const float *y, int n)
{
    double m = 0.0, mx = 0.0;
    int k, cnt = 0;
    for (k = 0; k < n; k++) {
        double e;
        if (rt[k] < 925.0 || rt[k] > 1075.0) continue;   /* outside window */
        e = 100.0 * (y[k] - rt[k]) / rt[k];              /* error in %     */
        m += e; cnt++;
        if (fabs(e) > mx) mx = fabs(e);
    }
    printf("  %-16s mean error %+6.2f %%  max |error| %5.2f %%  %s\n", name,
           m / cnt, mx, mx < 0.5 ? "ok" : "too large");
}

/* ---- run(): the scenarios ------------------------------------------------- */
static void run(void)
{
    static const char *gname[3] = {"naive gap", "gap once", "gap x3"};
    int n, g, N;
    double alpha16 = 2.0 / 17.0;           /* EMA "equivalent" to MA16    */

    /* the five sample arrays on the heap (see the note at the top)      */
    r = (float *)malloc(MAXS * sizeof(float));
    rt = (float *)malloc(MAXS * sizeof(float));
    yma = (float *)malloc(MAXS * sizeof(float));
    yema = (float *)malloc(MAXS * sizeof(float));
    isgap = (char *)malloc(MAXS);
    if (!r || !rt || !yma || !yema || !isgap) { printf("out of memory\n"); return; }

    /* (b) constant speed: noise/ripple suppression, all three gap modes */
    printf("(b) constant 3000 rpm, 1 s\n");
    for (g = 0; g < 3; g++) {
        n = make_speed(0, 1.0, g);
        printf(" gap handling: %s (%d samples)\n", gname[g], n);
        stat_const("raw", r, n);
        moving_average(r, n, 16, yma);  stat_const("MA16", yma, n);
        moving_average(r, n, 30, yma);  stat_const("MA30", yma, n);
        exp_smoother(r, n, alpha16, yema); stat_const("EMA 2/17", yema, n);
        if (g == GAP_NAIVE) {              /* show what the naive gap does */
            moving_average(r, n, 16, yma);
            exp_smoother(r, n, alpha16, yema);
            ap_size(72, 14);
            plot2f(yma + 400, yema + 400, 180,
                     "naive gap: MA16 (*) and EMA 2/17 (o), 180 samples");
        }
        if (g == GAP_THREE) {              /* and how clean MA30 gets      */
            moving_average(r, n, 30, yma);
            plot2f(r + 400, yma + 400, 180,
                     "gap x3: raw (*) and MA30 (o), 180 samples = 3 revolutions");
        }
    }

    /* (c) step: speed of response, N = 8, 16, 32 and the matching EMA   */
    printf("\n(c) step 3000 -> 5000 rpm, gap x3\n");
    n = make_speed(1, 1.0, GAP_THREE);
    for (N = 8; N <= 32; N *= 2) {
        char nm[32];                       /* filter name for the printout */
        sprintf(nm, "MA%d", N);
        moving_average(r, n, N, yma); stat_step(nm, yma, n);
        sprintf(nm, "EMA 2/%d", N + 1);
        exp_smoother(r, n, 2.0 / (N + 1), yema); stat_step(nm, yema, n);
    }
    {                                      /* plot around the step         */
        int k0;
        for (k0 = 0; k0 < n && rt[k0] < 4000.0; k0++) {}
        moving_average(r, n, 16, yma);
        exp_smoother(r, n, alpha16, yema);
        plot2f(yma + k0 - 10, yema + k0 - 10, 60,
                 "step: MA16 (*) and EMA 2/17 (o), samples -10..49");
    }

    /* (d) ramp: the lag error (compare with D of Ex. 3.1 c)              */
    printf("\n(d) ramp 2000 -> 5000 rpm in 1 s (3000 rpm/s), gap x3\n");
    n = make_speed(2, 1.4, GAP_THREE);
    for (N = 8; N <= 32; N *= 2) {
        char nm[32];
        sprintf(nm, "MA%d", N);
        moving_average(r, n, N, yma); stat_ramp(nm, yma, n);
        sprintf(nm, "EMA 2/%d", N + 1);
        exp_smoother(r, n, 2.0 / (N + 1), yema); stat_ramp(nm, yema, n);
    }

    /* (e) design case: strong acceleration at low speed (Ex. 3.3 d)      */
    printf("\n(e) design: 5000 rpm/s through 1000 rpm, error at 925..1075 rpm, gap x3\n");
    n = make_speed(3, 0.37, GAP_THREE);
    {
        static const int Ns[7] = {1, 2, 4, 8, 16, 30, 60};   /* MA lengths */
        int i;
        for (i = 0; i < 7; i++) {          /* tooth-domain MAs: lag vs ripple */
            char nm[32];
            sprintf(nm, "MA%d", Ns[i]);
            moving_average(r, n, Ns[i], yma); stat_design(nm, yma, n);
        }
        exp_smoother(r, n, 2.0 / 31.0, yema); stat_design("EMA 2/31", yema, n);
        moving_average(r, n, 30, yma);     /* MA30, then the LTI lag fix   */
        lag_compensate(yma, n, 30, yema);  stat_design("MA30 + comp.", yema, n);
        segment_speed(r, n, 30, yema);     stat_design("segment 180", yema, n);
        predict(yema, n, 30, yma);         stat_design("segment + pred.", yma, n);
        {                                  /* plot around the window       */
            int k0;
            for (k0 = 0; k0 < n && rt[k0] < 925.0; k0++) {}
            moving_average(r, n, 30, yema);
            plot2f(yema + k0 - 60, yma + k0 - 60, 120,
                   "(e) MA30 (*) and segment speed + prediction (o)");
        }
    }
}

/* ---- Arduino entry points ----------------------------------------------------
   The whole program runs ONCE in setup(); loop() stays empty.            */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
    delay(100);              /* let the UART settle                       */
    run();                   /* all scenarios (takes a while)             */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
