/*
 * Sheet 3, Exercise 3.1 -- convolution and smoothers in numbers
 * (student template)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its results (and ASCII plots) to the Serial Monitor.
 * (asciiplot.h in the same folder)
 *
 * (a) convolution as a table of products x[k] h[n-k], sum check
 * (b) impulse and step response of MA and EMA by iterating the
 *     difference equations; closed forms; 50 % / 90 % points
 * (c) noise gain, mean delay, ramp lag, EMA with the noise gain of an MA
 * (d) complex exponential as eigenfunction, |H| at the 2nd engine order
 *
 * The filters are written as "one sample in, one sample out" functions
 * (ma_step, ema_step) -- exactly as they would run in a real-time loop.
 *
 * ---------------------------------------------------------------------
 * How the program is organised (top to bottom)
 * ---------------------------------------------------------------------
 *   streaming filters   ma_t/ema_t + ma_step()/ema_step()      <- (b)
 *   closed forms        h_ma_formula() ... s_ema_formula()      <- (b)
 *   helpers             random numbers, printing, 50/90 % search
 *   response()          feeds delta[n] or u[n] into a filter
 *   characteristics()   sum h, noise gain, mean delay           <- (c)
 *   noise_test(), ramp_test(), ema_noise_gain()   measurements for (c)
 *   freq_resp()         H(Omega) = DTFT of h                    <- (d)
 *   eigen_test()        feeds e^{j Omega n}, prints y/x
 *   run()               the actual experiment, parts (a)..(d)   <- (a),(c)
 *   setup()/loop()      Arduino entry points
 *
 * ---------------------------------------------------------------------
 * Your tasks (TODO map) -- recommended order: (a), (b), (c), (d)
 * ---------------------------------------------------------------------
 *  (a) run(), block "(a) product table": compute and print each product
 *      x[k] h[n-k] and add it to y[n].
 *  (b) ma_step(), ema_step(): the two filters (everything else in (b),
 *      (c), (d) uses them -- do this first after (a)!), then the four
 *      closed-form functions h_ma_formula() ... s_ema_formula().
 *  (c) characteristics(): noise gain, mean delay, sum(1-s);
 *      run(), block "(c)": the bisection on a.
 *  (d) freq_resp(): H(Omega) as a sum.
 *  Until a TODO is done, the program still runs and prints trivial
 *  numbers (input passed through, zeros) -- so you can build after
 *  every single step and watch the corresponding output become right.
 */
#include <stdio.h>           /* printf: on the ESP32 Arduino core printf  */
                             /* goes to the Serial Monitor (UART0)        */
#include <stdlib.h>          /* general C library (kept for portability)  */
#include <math.h>            /* pow, fabs, cos, sin, hypot, M_PI          */
#include "asciiplot.h"       /* ap_size, ap_plot2: text plots, no GUI     */

#define MAXMA  64            /* max. moving-average length            */
                             /* (fixed array in the struct: no malloc) */
#define LH     1000          /* length of the computed impulse responses */
                             /* EMA a=15/17: a^1000 ~ 1e-55, so the     */
                             /* infinite h[n] is complete for all       */
                             /* practical purposes                      */

/* ---- streaming filters ------------------------------------------------ */
/* Why structs: each filter has its own state (memory of the past). Keeping
   the state in a struct lets the program run several independent copies
   of the same filter (eigen_test() needs two). This is the same pattern
   as a filter object in real ECU software.
   Note: in an .ino file all typedefs must come before the first function,
   because the Arduino tool inserts function prototypes there.            */
typedef struct {             /* moving average over N samples, at rest = 0 */
    int N, idx;              /* length N, idx = position of the OLDEST     */
                             /* input in buf = the slot to overwrite next  */
    double buf[MAXMA], sum;  /* ring buffer of the last N inputs and their */
                             /* running sum                                */
} ma_t;

typedef struct {             /* exponential smoother, at rest = 0          */
    double a, y;             /* coefficient a and the state y[n-1]         */
} ema_t;

typedef struct { double re, im; } cplx;   /* complex number for (d) */
                             /* own struct instead of complex.h: portable */
                             /* to every C compiler of the course         */

/* Reset an MA to "at rest": all past inputs 0, so sum = 0. Initial rest
   is required for an LTI system -- otherwise the response to delta[n]
   would not be the impulse response.                                    */
static void ma_init(ma_t *f, int N)
{
    int i;
    f->N = N; f->idx = 0; f->sum = 0.0;          /* length, ring pointer, sum */
    for (i = 0; i < MAXMA; i++) f->buf[i] = 0.0; /* empty history            */
}

/* (b) y[n] = y[n-1] + (x[n] - x[n-N]) / N with a ring buffer of the
   last N inputs; returns y[n]                                          */
/* Why recursive: the direct form sum_{k<N} x[n-k] / N costs N additions
   per sample; the running sum costs 2, independent of N. The ring buffer
   is needed because x[n-N] must be subtracted: the filter has to
   remember the last N inputs.                                          */
static double ma_step(ma_t *f, double x)
{
    /* TODO (b): running sum: add x, subtract the input of N samples ago
       (f->buf[f->idx]), store x there, advance f->idx (modulo f->N),
       return sum / N.
         Order matters: read the old value BEFORE you overwrite it.
         Check: the h_MA column of the table must show 1/16 = 0.0625 for
         n = 0..15 and 0 afterwards.                                    */
    (void)f;                 /* silences "unused parameter" until done  */
    return x;                /* placeholder: passes the input through    */
}

/* Initialise an EMA with coefficient a, at rest (y[-1] = 0). */
static void ema_init(ema_t *f, double a) { f->a = a; f->y = 0.0; }

/* (b) y[n] = a y[n-1] + (1-a) x[n]; returns y[n] */
/* Why it is cheap: 2 multiplications per sample for an INFINITELY long
   impulse response -- the state y[n-1] stores the whole past.          */
static double ema_step(ema_t *f, double x)
{
    /* TODO (b): y[n] = a y[n-1] + (1-a) x[n], state in f->y
         f->y holds y[n-1] on entry; update it and return the new value.
         Check: h_EMA[0] = 1 - a = 2/17 = 0.11765.                      */
    (void)f;                 /* silences "unused parameter" until done  */
    return x;                /* placeholder: passes the input through    */
}

/* ---- (b) closed forms ------------------------------------------------- */
/* Why: the iteration gives numbers, the closed form gives understanding
   (and the 50 %/90 % points by hand). The program compares both and
   prints the largest deviation -- it must be ~1e-16 when you are right. */
/* TODO (b): read the pattern off the printed table (and derive it from the
   difference equation), then return the closed forms of h[n] and s[n]
   for n >= 0. The program prints the max. deviation from the iteration.
     Hints: MA -- which values of h are equal, where does it end? s[n] is
     the running sum of h. EMA -- compute h[n+1]/h[n] from the table;
     s[n] is a geometric series.                                         */
static double h_ma_formula(int n, int N)     { (void)n; (void)N; return 0.0; }
static double s_ma_formula(int n, int N)     { (void)n; (void)N; return 0.0; }
static double h_ema_formula(int n, double a) { (void)n; (void)a; return 0.0; }
static double s_ema_formula(int n, double a) { (void)n; (void)a; return 0.0; }

/* ---- helpers ------------------------------------------------------------ */
/* Own random generator (linear congruential, glibc constants) instead of
   rand(): same sequence on every platform and in every run (fixed seed
   4711) -> reproducible numbers, comparable with the solution.         */
static unsigned rng = 4711u;               /* generator state = seed    */
static double urand(void)                  /* uniform in [-1, 1) */
{
    rng = rng * 1103515245u + 12345u;      /* LCG step, mod 2^32 by overflow */
    return (rng >> 1) / 1073741824.0 - 1.0;  /* 31 bits / 2^30 -> [0,2) - 1 */
}

/* rounding residue (e.g. -1e-17) and -0 printed as 0 */
/* (cosmetics: keeps the tables readable, "-0.00" would be confusing)   */
static double nz(double v) { return fabs(v) < 5e-9 ? 0.0 : v; }

/* first index n with s[n] >= level (-1 if never) */
/* The tolerance 1e-12 makes a value that is 0.5 in exact arithmetic but
   0.49999999999 after rounding count as "reached".                     */
static int first_reach(const double *s, int n, double level)
{
    int i;
    for (i = 0; i < n; i++) if (s[i] >= level - 1e-12) return i;  /* first hit */
    return -1;                                                   /* never     */
}

/* impulse (kind 0) or step (kind 1) response of an MA (N > 0) or an
   EMA (N == 0, coefficient a), length n, computed by iteration         */
/* Why by iteration: this is the definition h = S{delta}, s = S{u}; it
   works for every filter, also when no closed form is known.           */
static void response(int kind, int N, double a, double *out, int n)
{
    static ma_t ma;          /* static: 64 doubles would load the stack   */
    ema_t ema;               /* small, on the stack                       */
    int i;
    if (N > 0) ma_init(&ma, N); else ema_init(&ema, a);  /* start at rest */
    for (i = 0; i < n; i++) {
        double x = kind == 0 ? (i == 0 ? 1.0 : 0.0) : 1.0; /* delta or step */
        out[i] = N > 0 ? ma_step(&ma, x) : ema_step(&ema, x); /* one step */
    }
}

/* ---- (c) characteristics of an impulse response h[0..n-1] ------------- */
/* All four numbers come from h alone (no extra simulation):
     sum h        = DC gain, must be 1 for a smoother (no offset)
     noise gain   = sum h^2 = output/input variance for white noise
     D            = sum n h[n] = mean delay (centroid of h)
     sum (1 - s)  = area between the ideal and the real step response
   The results come back through pointers (C has one return value).    */
static void characteristics(const double *h, int n, double *sum, double *ng,
                            double *D, double *Ds)
{
    double s = 0.0, q = 0.0, d = 0.0, ds = 0.0;  /* accumulators, start 0 */
    int i;
    for (i = 0; i < n; i++) {
        s += h[i];                    /* s = step response s[i]          */
        /* TODO (c): accumulate the noise gain q = sum h^2, the mean delay
           d = sum n h[n] and ds = sum (1 - s[n])
             Use i as the index n. ds needs s[i], which is valid right here
             (after the line above).
             Check: MA16 gives noise gain 1/16 = 0.0625, D = 7.5.        */
    }
    *sum = s; *ng = q; *D = d; *Ds = ds;          /* hand back the results */
}

/* white-noise test: output variance / input variance (streaming) */
/* The measured counterpart of the noise gain: if sum h^2 is right, this
   ratio agrees with it up to the statistical scatter of 20000 samples. */
static double noise_test(int N, double a, int n)
{
    static ma_t ma;
    ema_t ema;
    double vx = 0.0, vy = 0.0;                    /* sums of squares in/out */
    int i;
    if (N > 0) ma_init(&ma, N); else ema_init(&ema, a);
    for (i = 0; i < n; i++) {
        double x = urand(), y = N > 0 ? ma_step(&ma, x) : ema_step(&ema, x);
        if (i >= 500) { vx += x * x; vy += y * y; }   /* skip start-up */
        /* (the first samples come out of a filter at rest: not yet
           stationary; mean is 0, so sum of squares ~ variance)         */
    }
    return vy / vx;                               /* variance ratio       */
}

/* ramp test x[n] = n: returns y[n] - n at n = nend (= -lag) */
/* The measured counterpart of D: a smoother follows a ramp with a
   constant lag. nend = 400 is long enough for the EMA start-up to die. */
static double ramp_test(int N, double a, int nend)
{
    static ma_t ma;
    ema_t ema;
    double y = 0.0;
    int i;
    if (N > 0) ma_init(&ma, N); else ema_init(&ema, a);
    for (i = 0; i <= nend; i++) y = N > 0 ? ma_step(&ma, (double)i) : ema_step(&ema, (double)i);
    return y - nend;                              /* negative = lagging    */
}

/* noise gain of the EMA from its computed impulse response */
/* (the function the bisection in run() evaluates for every trial a)    */
static double ema_noise_gain(double a)
{
    static double h[LH];                          /* static: 8 KB array   */
    double s, q, d, ds;
    response(0, 0, a, h, LH);                     /* h of the EMA with a  */
    characteristics(h, LH, &s, &q, &d, &ds);      /* only q is needed     */
    return q;
}

/* ---- (d) frequency response ------------------------------------------------ */

/* complex division a / b = a * conj(b) / |b|^2 (for y[n] / x[n]) */
static cplx cdiv(cplx a, cplx b)
{
    double d = b.re * b.re + b.im * b.im;         /* |b|^2                */
    cplx r = { (a.re * b.re + a.im * b.im) / d, (a.im * b.re - a.re * b.im) / d };
    return r;
}

/* H(Omega) = sum_k h[k] e^{-j Omega k} */
/* The DTFT of the impulse response, evaluated at ONE frequency. It is the
   factor that eigen_test() measures -- the two must agree.             */
static cplx freq_resp(const double *h, int n, double Om)
{
    cplx H = { 0.0, 0.0 };                        /* sum starts at 0      */
    int k;
    /* TODO (d): H = sum_k h[k] (cos(Om k) - j sin(Om k))
         Euler: e^{-j phi} = cos(phi) - j sin(phi); add the real parts to
         H.re and the imaginary parts to H.im, k = 0 .. n-1.
         Check: the H printed for MA16 matches its y[n]/x[n] line above;
         MA30 at Omega = 2 pi/30 gives |H| practically 0 (a zero).       */
    (void)h; (void)n; (void)Om; (void)k;          /* silences warnings    */
    return H;                                     /* placeholder: 0       */
}

/* feed x[n] = e^{j Omega n} (as cos and sin through two copies of the
   filter -- linearity) and print y[n]/x[n] for n = n0..n0+4             */
/* Why two copies: the filters work with real numbers. Because they are
   linear with real coefficients, S{cos + j sin} = S{cos} + j S{sin}.
   Why n0 = 300: the input starts at n = 0, not at -infinity; the ratio
   is constant only after the start-up has decayed.                     */
static void eigen_test(const char *name, int N, double a, double Om, int n0)
{
    static ma_t mc, ms;                           /* MA copies: cos, sin  */
    ema_t ec, es;                                 /* EMA copies: cos, sin */
    int n;
    if (N > 0) { ma_init(&mc, N); ma_init(&ms, N); }
    else       { ema_init(&ec, a); ema_init(&es, a); }
    printf("  %-10s y[n]/x[n] =", name);
    for (n = 0; n < n0 + 5; n++) {
        double xc = cos(Om * n), xs = sin(Om * n);   /* Re, Im of x[n]    */
        cplx x = { xc, xs }, y;
        y.re = N > 0 ? ma_step(&mc, xc) : ema_step(&ec, xc);  /* S{cos}   */
        y.im = N > 0 ? ma_step(&ms, xs) : ema_step(&es, xs);  /* S{sin}   */
        if (n >= n0) {                            /* only after start-up  */
            cplx r = cdiv(y, x);                  /* should be H(Omega)   */
            printf(" %.4f%+.4fj", nz(r.re), nz(r.im));
        }
    }
    printf("\n");
}

/* ---- run(): the experiment -------------------------------------------------
   Called once from setup(). Each block { ... } is one part of the
   exercise and prints its own section of the output.                    */
static void run(void)
{
    /* static: 3 x 1000 doubles = 24 KB -- too much for the 8 KB stack of
       the Arduino loop task on the ESP32; static arrays go to RAM.      */
    static double h[LH], s[LH], h2[LH];
    const double a16 = 15.0 / 17.0;  /* EMA coefficient for "N = 16":     */
                                     /* alpha = 2/(N+1) = 2/17, a = 1-alpha */
    int i, n;

    /* ---- (a) product table ------------------------------------------ */
    /* The convolution sum y[n] = sum_k x[k] h[n-k] written out as a table:
       row k = the input sample x[k] times the shifted h, column n = all
       products that add up to y[n] ("flip and shift" in table form).    */
    {
        double x[4] = { 1, 2, 0, -1 }, hh[3] = { 1, -1, 0.5 }, y[6] = { 0 };
        int nx = 4, nh = 3, ny = nx + nh - 1, k;  /* output length nx+nh-1 */
        double sx = 0, sh = 0, sy = 0;            /* sums for the check   */
        printf("(a) table of products x[k] h[n-k]\n      k  x[k] |");
        for (n = 0; n < ny; n++) printf("  n=%d  ", n);   /* column heads */
        printf("\n");
        for (k = 0; k < nx; k++) {                /* one row per x[k]     */
            printf("    %3d %5g |", k, x[k]);
            for (n = 0; n < ny; n++) {            /* one cell per y[n]    */
                /* TODO (a): if h[n-k] exists (0 <= n-k < nh): product
                   p = x[k] h[n-k], add it to y[n] and print it with
                   printf(" %6.2f", nz(p)); otherwise print "      ."
                     Why the test: h is only defined for 0..nh-1;
                     accessing hh[-1] or hh[3] is undefined behaviour in C
                     (it reads some other memory, no error message!).   */
                (void)hh; (void)nh;
                printf("      .");                /* placeholder: empty   */
            }
            printf("\n");
        }
        printf("    y[n]       |");               /* column sums = y[n]   */
        for (n = 0; n < ny; n++) printf(" %6.2f", nz(y[n]));
        printf("\n");
        /* sum check: sum_n y[n] = (sum x) (sum h) -- every product
           x[k] h[m] appears exactly once in the table                   */
        for (i = 0; i < nx; i++) sx += x[i];
        for (i = 0; i < nh; i++) sh += hh[i];
        for (i = 0; i < ny; i++) sy += y[i];
        printf("    sum y = %g,  sum x * sum h = %g * %g = %g\n", sy, sx, sh, sx * sh);
    }

    /* ---- (b) impulse and step responses by iteration ------------------ */
    /* MA16 and the EMA with alpha = 2/17 are the two filters compared
       throughout the sheet ("same smoothing" in the classical rule).     */
    {
        const int N = 16, NP = 40;               /* MA length, # of samples */
        double hm[40], sm[40], he[40], se[40];   /* h, s of MA and EMA      */
        double dev = 0.0;                        /* max |iteration-formula| */
        response(0, N, 0, hm, NP);  response(1, N, 0, sm, NP);   /* MA16 */
        response(0, 0, a16, he, NP); response(1, 0, a16, se, NP); /* EMA */
        printf("\n(b) responses by iteration, MA16 and EMA a = 15/17\n");
        printf("     n    h_MA     s_MA     h_EMA    s_EMA\n");
        for (n = 0; n < 24; n++)                 /* the table to read from */
            printf("    %2d  %.5f  %.5f  %.5f  %.5f\n", n, hm[n], sm[n], he[n], se[n]);
        for (n = 0; n < NP; n++) {               /* compare with formulas  */
            double d[4] = { hm[n] - h_ma_formula(n, N), sm[n] - s_ma_formula(n, N),
                            he[n] - h_ema_formula(n, a16), se[n] - s_ema_formula(n, a16) };
            for (i = 0; i < 4; i++) if (fabs(d[i]) > dev) dev = fabs(d[i]);
        }
        printf("    max |iteration - closed form| over n = 0..%d: %.2e\n", NP - 1, dev);
        /* 50 % / 90 % points of the step responses (rise time measures) */
        printf("    MA16      : 50%% at n = %2d, 90%% at n = %2d\n",
               first_reach(sm, NP, 0.5), first_reach(sm, NP, 0.9));
        printf("    EMA 15/17 : 50%% at n = %2d, 90%% at n = %2d\n",
               first_reach(se, NP, 0.5), first_reach(se, NP, 0.9));
        ap_size(60, 12);                         /* plot 60 x 12 characters */
        ap_plot2(sm, se, NP, "(b) step responses: MA16 (*), EMA 15/17 (o)");
    }

    /* ---- (c) noise gain, mean delay, ramp lag ------------------------- */
    /* For each filter: the numbers computed from h (characteristics) next
       to the measured ones (noise_test, ramp_test) -- theory and
       experiment in one line.                                            */
    {
        double sum, ng, D, Ds;
        int N;
        printf("\n(c) characteristics (from the computed impulse responses)\n");
        printf("    filter      sum h   noise gain  meas.(noise)  D=sum n h  sum(1-s)  ramp lag\n");
        response(0, 16, 0, h, LH);               /* h of MA16 (LH samples) */
        characteristics(h, LH, &sum, &ng, &D, &Ds);
        printf("    MA16       %.4f    %.5f     %.5f      %7.3f   %7.3f   %7.3f\n",
               sum, ng, noise_test(16, 0, 20000), D, Ds, -ramp_test(16, 0, 400));
        response(0, 0, a16, h, LH);              /* h of the EMA          */
        characteristics(h, LH, &sum, &ng, &D, &Ds);
        printf("    EMA 15/17  %.4f    %.5f     %.5f      %7.3f   %7.3f   %7.3f\n",
               sum, ng, noise_test(0, a16, 20000), D, Ds, -ramp_test(0, a16, 400));

        /* EMA with the noise gain of MA_N: bisection on a */
        /* Fair comparison: which EMA smooths noise exactly as well as
           MA_N? Then compare their delays. Bisection because NG(a) is
           monotonic in a and we only need a function evaluation.         */
        printf("\n    EMA with the noise gain of MA_N (bisection on a)\n");
        printf("      N   NG(MA)    D(MA)   a (bisection)  (N-1)/(N+1)   D(EMA)\n");
        for (N = 4; N <= 32; N *= 2) {           /* N = 4, 8, 16, 32      */
            double lo = 0.0, hi = 0.999, am = 0.5, dm;  /* search interval */
            int it;
            response(0, N, 0, h, LH);            /* the MA_N reference    */
            characteristics(h, LH, &sum, &ng, &D, &Ds);  /* -> ng, D      */
            for (it = 0; it < 40; it++) {         /* NG(a) decreases with a */
                am = 0.5 * (lo + hi);             /* middle of the interval */
                /* TODO (c): bisection -- compare ema_noise_gain(am) with the
                   noise gain ng of the MA and move lo or hi to am
                     If the EMA is still too noisy (NG larger than ng), the
                     solution has a larger a. 40 halvings: interval width
                     2^-40, far below the printed 8 digits.             */
                (void)lo; (void)hi; (void)ema_noise_gain;
            }
            response(0, 0, am, h2, LH);           /* EMA with the found a  */
            characteristics(h2, LH, &sum, &ng, &dm, &Ds);  /* its delay dm */
            printf("     %2d   %.5f  %6.3f   %.8f     %.8f    %6.3f\n", N, 1.0 / N, D,
                   am, (N - 1.0) / (N + 1.0), dm); /* compare a with law   */
        }
    }

    /* ---- (d) eigenfunction and |H| ------------------------------------ */
    /* Omega = 2 pi/30: on the 60-tooth wheel (one sample per 6 deg) this
       is 2 periods per revolution = the 2nd engine order, the speed ripple
       caused by the 4-cylinder combustions.                             */
    {
        double Om = 2.0 * M_PI / 30.0;
        int ord;
        printf("\n(d) x[n] = exp(j Omega n), Omega = 2 pi/30 (2nd engine order)\n");
        eigen_test("MA16", 16, 0, Om, 300);      /* measured y/x ...       */
        eigen_test("MA30", 30, 0, Om, 300);
        eigen_test("EMA 15/17", 0, a16, Om, 300);
        printf("    H(Omega) = sum h[k] e^{-j Omega k}:\n");   /* ... vs DTFT */
        response(0, 16, 0, h, LH);               /* keep h of MA16 in h    */
        {
            cplx H = freq_resp(h, LH, Om);
            printf("  MA16      H = %.4f%+.4fj  |H| = %.4f\n", nz(H.re), nz(H.im), hypot(H.re, H.im));
        }
        response(0, 30, 0, h2, LH);              /* h of MA30 in h2        */
        {
            cplx H = freq_resp(h2, LH, Om);
            printf("  MA30      H = %.4f%+.4fj  |H| = %.2e\n", nz(H.re), nz(H.im), hypot(H.re, H.im));
        }
        response(0, 0, a16, s, LH);              /* h of the EMA in s      */
        {
            cplx H = freq_resp(s, LH, Om);
            printf("  EMA 15/17 H = %.4f%+.4fj  |H| = %.4f\n", nz(H.re), nz(H.im), hypot(H.re, H.im));
        }
        /* |H| at the engine orders 1..6: order m = m periods per
           revolution = m periods per 60 samples -> Omega = 2 pi m / 60.
           Uses the three impulse responses kept in h, h2, s above.      */
        printf("\n    |H| at the engine orders (60 samples per revolution)\n");
        printf("    order  Omega    MA16    MA30    EMA 15/17\n");
        for (ord = 1; ord <= 6; ord++) {
            double O = 2.0 * M_PI * ord / 60.0;
            cplx A = freq_resp(h, LH, O), B = freq_resp(h2, LH, O), C = freq_resp(s, LH, O);
            printf("     %d    %.4f   %.4f  %.4f  %.4f\n", ord, O, hypot(A.re, A.im),
                   hypot(B.re, B.im), hypot(C.re, C.im));
        }
    }
}

/* ---- Arduino entry points ----------------------------------------------------
   The whole program runs ONCE in setup(); loop() is empty. The ESP32 is
   used as a "C computer", not as a real-time controller.                 */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
    delay(100);              /* let the UART settle, nothing gets lost    */
    run();                   /* the experiment                            */
    printf("\ndone.\n");     /* end marker: everything above is complete  */
}

void loop() {}               /* nothing to do afterwards                  */
