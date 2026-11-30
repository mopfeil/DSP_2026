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

#define FS        50000.0     /* time-domain sampling rate, Hz          */
#define T_REC     0.5         /* record length, s                       */
#define NS        25000       /* = FS * T_REC                           */
#define DT_CAP    2e-6        /* resolution of the edge time stamps, s  */
                              /* (part b: change to 20e-6 and rerun)    */
#define RPM0      1500.0      /* start speed                            */
#define RPM1      4500.0      /* end speed                              */
#define DTH       0.5         /* angle grid step, deg                   */
#define NA_CYC    1440        /* grid points per 720 deg cycle          */
                              /* (= 720 / DTH)                          */
#define MAXEDGE   2000        /* max. crank edges (0.5 s: ~1450)        */
#define MAXA      18000       /* max. grid points                       */
#define MAXCYC    (MAXA / NA_CYC + 1)   /* max. number of cycles        */
#define X_LSB     1e-4        /* V per LSB of the stored samples        */
#define TDEC      5           /* true angle stored every TDEC samples   */

/* All long arrays are allocated in run() (heap): the static RAM segment
   of the ESP32 is too small for them.                                   */
static int16_t *xs;           /* time samples x(n/FS), units of X_LSB   */
static double  *thr;          /* true unwrapped angle at n = 0, TDEC, ... */
static double  *te;           /* edge time stamps                       */
static char    *cam_e;        /* cam level at the edge                  */
static double  *the;          /* assigned (unwrapped) edge angle        */
static float   *xa;           /* signal on the angle grid               */
static double   ta_cyc[MAXCYC + 1];  /* time of every 720 deg grid point */

/* signal value (V) at time tq, linear between the two neighbouring
   samples at n/FS and (n+1)/FS                                        */
/* Why interpolation: the grid angles fall at arbitrary times, almost
   never exactly on a sample. Linear interpolation is the simplest
   choice; at 50 kHz the signal changes little between two samples.    */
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
static double true_angle(double tq)
{
    double u = tq * FS / TDEC;                       /* position in thr[] */
    int k = (int)floor(u);
    if (k > (NS - 1) / TDEC - 1) k = (NS - 1) / TDEC - 1;
    return thr[k] + (thr[k + 1] - thr[k]) * (u - k);
}

/* correlation coefficient of two sequences of length n */
/* Pearson: covariance / (std a * std b); 1 = same shape (independent of
   offset and gain). Two versions because the data come as float (angle
   grid) and as int16 (time samples) -- C has no templates.            */
static double corr_f(const float *a, const float *b, int n)
{
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;
    int i;
    for (i = 0; i < n; i++) { ma += a[i]; mb += b[i]; }   /* means       */
    ma /= n; mb /= n;
    for (i = 0; i < n; i++) {
        sab += (a[i] - ma) * (b[i] - mb);                 /* covariance  */
        saa += (a[i] - ma) * (a[i] - ma);                 /* variances   */
        sbb += (b[i] - mb) * (b[i] - mb);
    }
    return sab / sqrt(saa * sbb);
}
static double corr_s(const int16_t *a, const int16_t *b, int n)
{
    double ma = 0, mb = 0, sab = 0, saa = 0, sbb = 0;
    int i;
    for (i = 0; i < n; i++) { ma += a[i]; mb += b[i]; }   /* means       */
    ma /= n; mb /= n;
    for (i = 0; i < n; i++) {
        sab += (a[i] - ma) * (b[i] - mb);                 /* covariance  */
        saa += (a[i] - ma) * (a[i] - ma);                 /* variances   */
        sbb += (b[i] - mb) * (b[i] - mb);
    }
    return sab / sqrt(saa * sbb);
}

/* min and max of every plot column (2 values per column), so that the
   plot of a long sequence needs only a short double array             */
/* (a cycle has ~1000-2000 values, the plot 72 columns: plotting the
   min/max envelope keeps short peaks visible, plain decimation would
   miss them)                                                           */
#define PW 72                 /* plot width in characters               */
static void minmax_f(double *d, const float *s, int n)
{
    int c, i;
    for (c = 0; c < PW; c++) {                    /* column c covers ... */
        int i0 = (int)((long)c * n / PW), i1 = (int)((long)(c + 1) * n / PW);
        double mn = s[i0], mx = s[i0];            /* ... samples i0..i1-1 */
        for (i = i0 + 1; i < i1; i++) { if (s[i] < mn) mn = s[i]; if (s[i] > mx) mx = s[i]; }
        d[2 * c] = mn; d[2 * c + 1] = mx;
    }
}
static void minmax_s(double *d, const int16_t *s, int n)
{
    int c, i;
    for (c = 0; c < PW; c++) {
        int i0 = (int)((long)c * n / PW), i1 = (int)((long)(c + 1) * n / PW);
        double mn = s[i0], mx = s[i0];
        for (i = i0 + 1; i < i1; i++) { if (s[i] < mn) mn = s[i]; if (s[i] > mx) mx = s[i]; }
        d[2 * c] = mn * X_LSB; d[2 * c + 1] = mx * X_LSB;   /* in volts */
    }
}

/* two curves of 2*PW min/max values, x axis labelled x0 .. x1 */
/* Uses the low-level asciiplot API (clear / curve / print) to draw both
   curves into one canvas with a common y range.                        */
static void plot2(const double *y1, const double *y2, double x0, double x1,
                  const char *title)
{
    static char cv[200 * 80];                     /* character canvas     */
    double lo1, hi1, lo2, hi2;
    ap_size(PW, 20);
    ap_range(y1, 2 * PW, &lo1, &hi1);             /* y range of each ...  */
    ap_range(y2, 2 * PW, &lo2, &hi2);
    if (lo2 < lo1) lo1 = lo2;                     /* ... and the union    */
    if (hi2 > hi1) hi1 = hi2;
    ap_clear(cv, lo1, hi1);
    ap_curve(cv, y1, 2 * PW, lo1, hi1, '*');
    ap_curve(cv, y2, 2 * PW, lo1, hi1, 'o');
    ap_print(cv, lo1, hi1, x0, x1, title);
}

/* ---- run(): simulation and parts a) .. c) ---------------------------------- */
static void run(void)
{
    es_engine_t e;                         /* the virtual engine          */
    int n, k, ne = 0, kref = -1, na, c, ncyc, L;
                    /* ne: # edges, kref: first reference edge (-1: none),
                       na: # grid points, ncyc: # cycles, L: segment length */
    double unwrap = 0.0, dt = 1.0 / FS;    /* angle offset, sample period */

    xs    = (int16_t *)malloc(NS * sizeof(int16_t));
    thr   = (double *)malloc(((NS - 1) / TDEC + 1) * sizeof(double));
    te    = (double *)malloc(MAXEDGE * sizeof(double));
    the   = (double *)malloc(MAXEDGE * sizeof(double));
    cam_e = (char *)malloc(MAXEDGE);
    xa    = (float *)malloc(MAXA * sizeof(float));
    if (!xs || !thr || !te || !the || !cam_e || !xa) {
        printf("out of memory\n");
        return;
    }

    /* ------------- simulation (given) -------------------------------- */
    /* Produces what an ECU would record: time samples of the ion current,
       time stamps of the crank edges and the cam level at each edge.    */
    es_init(&e, RPM0, 7u);              /* start speed, fixed seed        */
    e.knock_prob = 0.0;                 /* no knock: deterministic shape  */
    for (n = 0; n < NS; n++) {
        double t = n * dt, th0, th1;
        long m;
        xs[n] = (int16_t)lround(es_ion(&e) / X_LSB);   /* sample at n/FS */
        if (n % TDEC == 0) thr[n / TDEC] = unwrap + e.theta;  /* truth   */
        /* advance to the next sample instant; the speed is constant
           within one step, so the angle grows linearly                  */
        e.rpm = RPM0 + (RPM1 - RPM0) * t / T_REC;           /* speed ramp */
        th0 = unwrap + e.theta;
        es_advance(&e, dt);
        if (unwrap + e.theta < th0) unwrap += 720.0;  /* theta wrapped at 720 */
        th1 = unwrap + e.theta;
        /* rising crank edges at 6 deg * m (teeth 0..57 of every turn)
           in (th0, th1]: exact time, then the input-capture time stamp  */
        for (m = (long)floor(th0 / 6.0) + 1; 6.0 * m <= th1; m++) {
            double tedge = t + dt * (6.0 * m - th0) / (th1 - th0);  /* exact */
            if (m % 60 >= 58 || ne >= MAXEDGE) continue;  /* missing teeth */
            /* first capture tick at or after the edge; -1e-9 keeps an
               edge that lies exactly on a tick from moving one tick on  */
            te[ne]    = ceil(tedge / DT_CAP - 1e-9) * DT_CAP;
            cam_e[ne] = fmod(6.0 * m, 720.0) < 180.0;   /* es_cam() level */
            ne++;
        }
    }
    printf("simulated %.1f s, %d samples, %d crank edges, %.0f -> %.0f rpm, "
           "DT_CAP = %.0f us\n", T_REC, NS, ne, RPM0, RPM1, DT_CAP * 1e6);

    /* ------------- a) angle of every crank edge ---------------------- */
    /* gap: edge-to-edge time > 2 x previous one (nominal ratio 3).
       The first edge after the gap is tooth 0 (0 or 360 deg, cam decides). */
    /* Why the cam: the crank turns twice per engine cycle (720 deg); the
       crank wheel alone cannot tell the two turns apart. The cam turns
       once per cycle and is HIGH for 0..180 deg -> it resolves 0 vs 360. */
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
    if (kref < 0) {                   /* (a) not done: nothing to resample */
        printf("a) TODO: no reference edge found -- complete part (a)\n");
        return;
    }
    printf("a) first reference edge: #%d at t = %.3f ms, angle %.0f deg, "
           "last edge angle %.0f deg\n", kref, te[kref] * 1e3, the[kref], the[ne - 1]);

    /* ------------- b) resampling onto the angle grid ----------------- */
    /* Grid theta_m = theta_0 + m * DTH, starting at the reference edge.
       For each grid angle: angle -> time (b1), time -> value (b2), and
       the grid error against the true angle (grading only).             */
    {
        int ke = kref;                 /* edge index: the[ke] <= th        */
        double th0 = the[kref], emax = 0.0, erms = 0.0;
        na = 0;
        while (na < MAXA) {
            double th = th0 + na * DTH, tq, err;     /* grid angle         */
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
            if (tq * FS > NS - 1) break;             /* beyond last sample */
            /* time -> value: linear between two signal samples (b2)  */
            xa[na] = (float)x_at(tq);
            if (na % NA_CYC == 0) ta_cyc[na / NA_CYC] = tq;  /* cycle start */
            /* angle error of the grid point: true angle at tq - th,
               modulo 720 deg (the cam fixes the phase in the cycle)     */
            err = true_angle(tq) - th;
            err -= 720.0 * floor(err / 720.0 + 0.5);  /* to -360 .. 360    */
            if (fabs(err) > emax) emax = fabs(err);   /* max error         */
            erms += err * err;                        /* for the rms       */
            na++;
        }
        printf("b) %d grid points (%.1f deg step), angle error of the grid: "
               "max %.4f deg, rms %.4f deg\n", na, DTH, emax, sqrt(erms / na));
    }

    /* ------------- c) cycle-to-cycle similarity ---------------------- */
    ncyc = (na - 1) / NA_CYC;          /* complete cycles on the grid */
    /* time domain: segments of fixed length L (= first cycle, in samples)
       that start exactly at the beginning of each cycle (perfect sync!).
       The only difference between the segments is the engine speed.     */
    {
        static double p1[2 * PW], p2[2 * PW];        /* plot data          */
        int nlast = 0, n0 = (int)(ta_cyc[0] * FS + 0.5);  /* cycle 1 start */
        L = (int)((ta_cyc[1] - ta_cyc[0]) * FS + 0.5);    /* its length    */
        printf("c) %d complete cycles in the angle domain; first cycle lasts %d samples (%.2f ms)\n",
               ncyc, L, L / FS * 1e3);
        printf("   cycle   rpm(mean)  samples/cycle  corr(time domain)  corr(angle domain)\n");
        for (c = 0; c < ncyc; c++) {
            int nc = (int)(ta_cyc[c] * FS + 0.5);    /* start sample of c  */
            double dur = ta_cyc[c + 1] - ta_cyc[c];  /* cycle duration, s  */
            /* angle domain: cycle c against cycle 1, 1440 points each    */
            double rt, ra = corr_f(xa, xa + c * NA_CYC, NA_CYC);
            if (nc + L > NS) break;          /* time segment would not fit */
            rt = corr_s(xs + n0, xs + nc, L);        /* time domain        */
            nlast = nc;
            /* 720 deg = 2 revolutions in dur s -> mean rpm = 120 / dur  */
            printf("   %3d     %6.0f      %6.0f         %7.3f            %7.4f\n",
                   c + 1, 120.0 / dur, dur * FS, rt, ra);
        }
        /* plots: first and last complete cycle in both domains */
        minmax_s(p1, xs + n0, L);
        minmax_s(p2, xs + nlast, L);
        plot2(p1, p2, 0, L - 1,
              "time domain: cycle 1 (*) and last fitting cycle (o), samples");
        minmax_f(p1, xa, NA_CYC);
        minmax_f(p2, xa + (ncyc - 1) * NA_CYC, NA_CYC);
        plot2(p1, p2, 0, 720,
              "angle domain: cycle 1 (*) and last cycle (o), deg");
    }
    free(xs); free(thr); free(te); free(the); free(cam_e); free(xa);
}

/* ---- Arduino entry points: the program runs ONCE in setup() ------------ */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
    delay(100);              /* let the UART settle                       */
    run();                   /* simulation and parts a) .. c)             */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
