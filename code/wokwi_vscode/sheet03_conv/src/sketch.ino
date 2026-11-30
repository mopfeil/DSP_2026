/*
 * Sheet 3, Exercise 3.2 -- convolution engine (student template)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its results (and ASCII plots) to the Serial Monitor.
 * Why the ESP32 and not the Uno: 320 KB RAM instead of 2 KB, and "double"
 * is a real 64-bit double (on the Uno double = float).
 * (asciiplot.h in the same folder)
 *
 * (a) linear convolution y = x * h, check with the example of Ex. 3.1
 * (b) commutativity, associativity, distributivity, numerically
 * (c) exponential smoother: recursion vs. convolution with truncated h
 * (d) cascade of two moving averages = triangular impulse response
 *
 * ---------------------------------------------------------------------
 * How the program is organised (top to bottom)
 * ---------------------------------------------------------------------
 *   conv()          the convolution routine, used by ALL parts   <- (a)
 *   helpers         random numbers, max. deviation, printing
 *   exp_smooth()    the recursive smoother                        <- (c)
 *   run()           the experiments (a)..(d)                      <- (c)
 *   setup()/loop()  Arduino entry points
 *
 * ---------------------------------------------------------------------
 * Your tasks (TODO map)
 * ---------------------------------------------------------------------
 *  (a) conv(): the double loop of the convolution sum. Everything else
 *      calls conv(), so (b) and (d) give meaningful numbers only after (a).
 *  (b) no code: the tests are ready, interpret the printed deviations.
 *  (c) exp_smooth(): the recursion; run(), block (c): fill h[] with the
 *      impulse response of the smoother (one line).
 *  (d) no code: interpret the printed triangle and step responses.
 *  Until a TODO is done, the program runs and prints trivial numbers.
 */
#include <stdio.h>           /* printf -> Serial Monitor on the ESP32     */
#include <stdlib.h>          /* general C library (kept for portability)  */
#include <math.h>            /* fabs, pow                                 */
#include "asciiplot.h"       /* ap_size, ap_stem, ap_plot2: text plots    */

#define MAXN 1200          /* long sequences: 1000 + 160 - 1 samples   */
                           /* (part (c): 1000 inputs, h up to L = 160)  */
#define MAXH 256           /* short sequences (h, g, intermediate results) */

/* ---- (a) y[n] = sum_k x[k] h[n-k],  n = 0 .. nx+nh-2 ------------------ */
/* Why a function: the same routine is used for every experiment, so a
   single correct implementation is tested many times (by (a) against the
   hand result of Ex. 3.1, by (b) against itself).
   Interface: x has nx samples, h has nh samples, both start at index 0;
   the caller provides y with room for nx+nh-1 samples; the return value
   is that output length (so the caller does not have to compute it).   */
static int conv(const double *x, int nx, const double *h, int nh, double *y)
{
    int n, ny = nx + nh - 1;   /* full linear convolution: nx+nh-1 outputs */
    (void)x; (void)h;          /* silences "unused" warnings until done    */
    /* TODO (a): y[n] = sum_k x[k] h[n-k] for n = 0..ny-1; let k run only
       over the indices where both x[k] and h[n-k] exist.
         Outer loop over n, inner loop over k, sum in a local double.
         The valid k: 0 <= k <= nx-1  (x exists)  and
                      0 <= n-k <= nh-1 (h exists), i.e. n-nh+1 <= k <= n.
         Compute the two limits once per n (max of the lower bounds, min
         of the upper bounds) instead of testing inside the loop: that
         avoids out-of-range reads, which C does NOT report.
         Check: the example (a) gives y = 1 1 -1.5 0 1 -0.5.             */
    for (n = 0; n < ny; n++) y[n] = 0.0;   /* placeholder: all zeros     */
    return ny;
}

/* ---- helpers --------------------------------------------------------- */
/* Own random generator (linear congruential) instead of rand(): the same
   "random" test sequences in every run -> reproducible numbers.        */
static unsigned rng = 4711u;                      /* state = fixed seed   */
static double urand(void)                         /* uniform in [-1, 1)   */
{
    rng = rng * 1103515245u + 12345u;             /* LCG step, mod 2^32   */
    return (rng >> 1) / 1073741824.0 - 1.0;       /* 31 random bits */
}

/* max |a[i] - b[i]|: one number that says how far two results differ */
static double maxdiff(const double *a, const double *b, int n)
{
    double m = 0.0;
    int i;
    for (i = 0; i < n; i++) if (fabs(a[i] - b[i]) > m) m = fabs(a[i] - b[i]);
    return m;
}

/* print "name = v0 v1 v2 ..." on one line (%g: short, no trailing zeros) */
static void print_seq(const char *name, const double *v, int n)
{
    int i;
    printf("%s =", name);
    for (i = 0; i < n; i++) printf(" %g", v[i]);
    printf("\n");
}

/* ---- (c) recursive exponential smoother y[n] = a y[n-1] + (1-a) x[n] -- */
/* The IIR form: one state variable instead of a long impulse response.
   Processes a whole array at once (offline), unlike the streaming
   ema_step() of Ex. 3.1 -- the arithmetic is the same.                 */
static void exp_smooth(const double *x, int n, double a, double *y)
{
    int i;
    (void)a;                   /* silences "unused" warning until done    */
    /* TODO (c): recursion y[n] = a y[n-1] + (1-a) x[n], initially at rest
         "At rest" = y[-1] = 0: keep the state in a local double that
         starts at 0, update it for every i and store it in y[i].
         Check: the last line of (c) ("step response vs. 1 - a^(n+1)")
         must show a deviation ~1e-16.                                   */
    for (i = 0; i < n; i++) y[i] = x[i];   /* placeholder: pass through  */
}

/* ---- run(): the experiments ------------------------------------------------ */
static void run(void)
{
    /* static RAM of the ESP32 is limited (~100 KB): only x, y1, y2 are long */
    /* (static, not local: 3 x 1200 doubles = 29 KB would overflow the
       8 KB stack of the Arduino loop task)                               */
    static double x[MAXN], y1[MAXN], y2[MAXN];
    static double h[MAXH], g[MAXH], t1[MAXH], t2[MAXH], xh[MAXH];
    int i, n, L;

    /* (a) example of Exercise 3.1 a) */
    /* Small known case first: if this does not match the table of Ex. 3.1,
       nothing else can be trusted.                                       */
    {
        double xe[4] = { 1, 2, 0, -1 }, he[3] = { 1, -1, 0.5 }, ye[6];
        n = conv(xe, 4, he, 3, ye);               /* n = 4 + 3 - 1 = 6    */
        printf("(a) x * h for the example of Ex. 3.1:\n");
        print_seq("    x", xe, 4); print_seq("    h", he, 3); print_seq("    y", ye, n);
    }

    /* (b) algebraic properties with random sequences */
    /* Random test data: no special structure that could hide an index
       error (with "nice" numbers like 1, 2, 0.5 the results are exact
       and a rounding test would prove nothing).                         */
    for (i = 0; i < 200; i++) x[i] = urand();     /* x: 200 samples       */
    for (i = 0; i < 50; i++)  h[i] = urand();     /* h:  50 samples       */
    for (i = 0; i < 30; i++)  g[i] = urand();     /* g:  30 samples       */
    /* commutativity: x*h and h*x, length 200+50-1 = 249                  */
    conv(x, 200, h, 50, y1);  conv(h, 50, x, 200, y2);
    printf("\n(b) commutativity   max|x*h - h*x|             = %.2e\n",
           maxdiff(y1, y2, 249));
    /* associativity: two different orders of the same three-fold
       convolution, length 200+50+30-2 = 278 (t1, t2: intermediate results) */
    conv(x, 200, h, 50, t1);  conv(t1, 249, g, 30, y1);        /* (x*h)*g */
    conv(h, 50, g, 30, t2);   conv(x, 200, t2, 79, y2);        /* x*(h*g) */
    printf("    associativity   max|(x*h)*g - x*(h*g)|     = %.2e\n",
           maxdiff(y1, y2, 278));
    /* distributivity: h + g needs equal lengths -> g is padded with zeros
       to 50 samples; likewise x*g (229 samples) is padded to 249         */
    for (i = 0; i < 50; i++) xh[i] = h[i] + (i < 30 ? g[i] : 0.0);  /* h+g */
    conv(x, 200, xh, 50, y1);                                  /* x*(h+g) */
    conv(x, 200, h, 50, t1);  conv(x, 200, g, 30, t2);         /* x*h, x*g */
    for (i = 0; i < 249; i++) y2[i] = t1[i] + (i < 229 ? t2[i] : 0.0);
    printf("    distributivity  max|x*(h+g) - (x*h + x*g)| = %.2e\n",
           maxdiff(y1, y2, 249));

    /* (c) exponential smoother: recursion vs. truncated convolution */
    /* The IIR filter has an infinitely long h. A convolution can only use
       L samples of it -- how large must L be, and what does it cost?     */
    {
        double a = 0.9;                           /* EMA coefficient      */
        int nx = 1000;                            /* input length         */
        /* test input: step at n = 100 plus uniform noise of +-0.2        */
        for (i = 0; i < nx; i++) x[i] = (i >= 100 ? 1.0 : 0.0) + 0.2 * urand();
        exp_smooth(x, nx, a, y1);                 /* reference: recursion */
        printf("\n(c) exponential smoother a = %.2f, %d samples\n", a, nx);
        printf("      L   max|recursive - conv|   a^L      mult./sample\n");
        for (L = 10; L <= 160; L *= 2) {          /* L = 10, 20, 40, 80, 160 */
            /* TODO (c): h[i] = impulse response of the smoother, i < L
                 Use the closed form h[n] you found in Ex. 3.1 b) (with
                 this a). The placeholder is delta[n] (no filtering).   */
            for (i = 0; i < L; i++) h[i] = (i == 0);
            conv(x, nx, h, L, y2);                /* FIR approximation    */
            /* compare: the error should follow a^L (the missing tail)   */
            printf("    %3d   %.3e           %.3e   %d (recursion: 2)\n",
                   L, maxdiff(y1, y2, nx), pow(a, L), L);
        }
        /* step response check: s[n] = 1 - a^(n+1) */
        /* (the closed form of Ex. 3.1 b), now tested against the recursion) */
        for (i = 0; i < 60; i++) x[i] = 1.0;      /* unit step            */
        exp_smooth(x, 60, a, y1);                 /* recursion            */
        for (i = 0; i < 60; i++) y2[i] = 1.0 - pow(a, i + 1);  /* formula */
        printf("    step response vs. 1 - a^(n+1): max deviation %.2e\n",
               maxdiff(y1, y2, 60));
    }

    /* (d) cascade of two 8-point moving averages */
    /* Two filters in series = one filter with h1 * h2 (associativity).
       The cascade of two MAs is the simplest "better" smoother.          */
    {
        int N = 8;
        for (i = 0; i < N; i++) h[i] = 1.0 / N;   /* h of MA8: rectangle  */
        n = conv(h, N, h, N, g);                     /* h * h */
        /* times 64 = 1/(1/8)^2: shows the integer pattern of the result */
        printf("\n(d) h_MA8 * h_MA8 (length %d), times 64:", n);
        for (i = 0; i < n; i++) printf(" %g", 64.0 * g[i]);
        printf("\n");
        ap_size(60, 10);                          /* plot size 60 x 10    */
        ap_stem(g, n, "(d) impulse response of two cascaded 8-point MAs");
        /* step responses: one MA vs. cascade */
        for (i = 0; i < 40; i++) x[i] = i >= 5 ? 1.0 : 0.0;  /* step at n=5 */
        conv(x, 40, h, N, y1);                    /* one MA8 (first 40)   */
        conv(x, 40, g, n, y2);                    /* cascade (first 40)   */
        ap_size(60, 12);
        ap_plot2(y1, y2, 40, "(d) step response: one MA8 (*), cascade (o)");
        /* sum (DC gain) and centroid (mean delay D = sum n g / sum g)    */
        {
            double s = 0.0, c = 0.0;
            for (i = 0; i < n; i++) { s += g[i]; c += i * g[i]; }
            printf("    sum of h*h = %.6f, centroid = %.2f samples "
                   "(one MA8: %.2f)\n", s, c / s, (N - 1) / 2.0);
        }
    }
}

/* ---- Arduino entry points ----------------------------------------------------
   The whole program runs ONCE in setup(); loop() stays empty.            */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
    delay(100);              /* let the UART settle                       */
    run();                   /* the experiments                           */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
