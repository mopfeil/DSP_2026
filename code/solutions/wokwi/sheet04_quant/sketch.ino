/*
 * Sheet 4, Exercise 4.3 -- Quantisation noise and sampling jitter
 * (REFERENCE SOLUTION)
 *
 * ESP32 used as a plain C computer: no circuit, the program runs once in
 * setup() and prints its results (and ASCII plots) to the Serial Monitor.
 * (asciiplot.h in the same folder)
 *
 * a) quantise a full-scale sine with N = 4..16 bits, measure the SNR and
 *    compare with 6.02 N + 1.76 dB
 * b) same for a sine 20 dB below full scale
 * c) ideal (unquantised) sampling with Gaussian timing jitter sigma_j:
 *    SNR versus signal frequency, compare with -20 log10(2 pi f sigma_j)
 * d) ADC with 12 bit AND jitter: effective number of bits (ENOB)
 *
 * The sample arrays are float (on the heap) to fit into the RAM of the
 * ESP32; all computations and sums are done in double. float is exact
 * enough here: its rounding error (~1e-7 relative) is far below the
 * smallest error measured (16 bit: ~1e-5).
 * The ESP32 computes double in software: the run takes a while.
 *
 * ---------------------------------------------------------------------
 * How the program is organised (top to bottom)
 * ---------------------------------------------------------------------
 *   urand(), grand()  random numbers: uniform, Gaussian (for the jitter)
 *   quantise()        the ADC model: N-bit mid-tread quantiser   <- (a)
 *   snr_db()          measures the SNR of a distorted signal     <- (a)
 *   run_quant()       sine -> quantiser -> SNR          (parts a, b)
 *   run_jitter()      sine sampled at jittered instants -> SNR   <- (c)
 *   run()             the tables of a) .. d)
 * Principle of every measurement: x[] = ideal samples (the reference),
 * y[] = the same samples after the imperfection; the error is y - x.
 *
 * ---------------------------------------------------------------------
 * Solution map
 * ---------------------------------------------------------------------
 *  (a) quantise(): round to the nearest step with floor(x/delta + 0.5),
 *      clip to the 2^N codes; snr_db(): 10 log10(sum x^2 / sum e^2).
 *  (c) run_jitter(): the sine evaluated at t + sj * grand().
 *  Parts b and d use the same functions (amplitude 0.1, nbits = 12).
 */
#include <stdio.h>           /* printf -> Serial Monitor on the ESP32     */
#include <stdlib.h>          /* malloc, free                              */
#include <math.h>            /* sin, floor, log10, sqrt, log, cos, pow    */
#include "asciiplot.h"       /* ap_size, ap_stem: text plots              */

#define FS   50000.0       /* sampling rate, Hz                         */
#define NS   10000         /* number of samples (0.2 s)                 */
#define F0   1234.5        /* test frequency, not commensurate with FS  */
                           /* (otherwise the error repeats periodically */
                           /*  and is not "noise" -- see Ex. 4.2 d)     */

/* ---------------- small Gaussian random generator ------------------ */
/* xorshift32: tiny, fast, the same sequence on every platform (fixed
   seed) -> reproducible results.                                       */
static unsigned int rng = 2463534242u;      /* state = seed             */
static double urand(void)                   /* uniform in (0,1) */
{
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;   /* xorshift  */
    /* top 24 bits, +0.5: never exactly 0 or 1 (log(0) in grand()!)     */
    return ((rng >> 8) + 0.5) / 16777216.0;
}
static double grand(void)                   /* N(0,1), Box-Muller */
{
    /* two uniform numbers -> one standard normal number (mean 0, std 1) */
    double u1 = urand(), u2 = urand();
    return sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2);
}

/* ---------------- (a) uniform mid-tread quantiser ------------------ */
/* full-scale range [-1, 1), N bits: step delta = 2 / 2^N,
   output codes -2^(N-1) .. 2^(N-1)-1 (clipped), returns the value */
/* "Mid-tread": 0 is an output level (the input 0 gives exactly 0), as in
   an ADC with code 0 at mid-scale. Returning q * delta instead of the
   code q keeps x and y in the same units, so y - x is the error.        */
static double quantise(double x, int nbits)
{
    double delta = 2.0 / (double)(1L << nbits);        /* step size       */
    long q = (long)floor(x / delta + 0.5);              /* nearest code    */
                     /* (floor(.. + 0.5) rounds correctly also for x < 0) */
    long qmax = (1L << (nbits - 1)) - 1, qmin = -(1L << (nbits - 1));
    if (q > qmax) q = qmax;                             /* clip: only 2^N  */
    if (q < qmin) q = qmin;                             /* codes exist     */
    return q * delta;                                   /* code -> value   */
}

/* SNR in dB of x (reference) and its distorted version y */
/* SNR = 10 log10(signal power / error power); the sums replace the
   means (both have the same number of terms, n cancels).              */
static double snr_db(const float *x, const float *y, int n)
{
    double ps = 0.0, pe = 0.0;            /* signal and error power (sums) */
    int i;
    for (i = 0; i < n; i++) {
        double e = (double)y[i] - x[i];   /* error of sample i             */
        ps += (double)x[i] * x[i];
        pe += e * e;
    }
    return 10.0 * log10(ps / pe);         /* power ratio in dB             */
}

static float *x, *y;                         /* NS samples each (heap) */
                                             /* x = ideal, y = distorted */

/* quantised sine of amplitude A: returns measured SNR */
static double run_quant(double A, int nbits)
{
    int n;
    for (n = 0; n < NS; n++) {
        /* ideal sample of the sine (phase 0.3 rad: arbitrary start)    */
        x[n] = (float)(A * sin(2.0 * M_PI * F0 * n / FS + 0.3));
        y[n] = (float)quantise(x[n], nbits);      /* the same, quantised */
    }
    return snr_db(x, y, NS);
}

/* jittered sampling of a sine with frequency f, jitter std sj (s);
   if nbits > 0 the jittered sample is also quantised */
/* The reference x[n] is the sine at the IDEAL instant n/FS; y[n] is the
   value the ADC really gets, at a slightly wrong instant.              */
static double run_jitter(double f, double sj, int nbits)
{
    double A = 0.999, v;                      /* just below full scale  */
    int n;
    for (n = 0; n < NS; n++) {
        double t = n / FS;                    /* ideal sampling instant */
        x[n] = (float)(A * sin(2.0 * M_PI * f * t + 0.3));     /* ideal  */
        /* the value the ADC really gets: the same sine at the jittered
           instant t + delta_n, delta_n ~ N(0, sj^2)                      */
        v = A * sin(2.0 * M_PI * f * (t + sj * grand()) + 0.3);
        if (nbits > 0) v = quantise(v, nbits);  /* part d: plus ADC     */
        y[n] = (float)v;
    }
    return snr_db(x, y, NS);
}

/* ---------------- run(): the tables of a) .. d) ---------------------- */
static void run(void)
{
    static double dev[13];                    /* SNR deviations, N=4..16 */
    static const double fj[] = {100, 1000, 3000, 6500, 10500, 20000};  /* Hz */
                                              /* (6500, 10500: knock modes) */
    static const double sj[] = {0.1e-6, 1e-6, 4e-6};   /* jitter std, s  */
    int i, k;

    /* 2 x 40 KB: on the heap, the static RAM of the ESP32 is limited    */
    x = (float *)malloc(NS * sizeof(float));
    y = (float *)malloc(NS * sizeof(float));
    if (!x || !y) { printf("out of memory\n"); return; }

    /* ---------------- a) + b) quantisation ---------------- */
    printf("a/b) quantised sine, f0 = %.1f Hz, fs = %.0f Hz, %d samples\n",
           F0, FS, NS);
    printf("  N   SNR(full scale)  6.02N+1.76   SNR(-20 dBFS)  expected\n");
    for (i = 0; i < 13; i++) {
        int N = 4 + i;                                /* N = 4 .. 16     */
        double delta = 2.0 / (double)(1L << N);       /* step size       */
        double s1 = run_quant(1.0 - delta / 2, N);   /* full scale, no clip */
        double s2 = run_quant(0.1, N);                /* -20 dBFS        */
        double th = 6.02 * N + 1.76;                  /* the rule        */
        dev[i] = s1 - th;                             /* for the plot    */
        /* -20 dBFS: signal power 1/100 -> 20 dB less SNR expected       */
        printf(" %2d   %8.2f dB     %8.2f dB    %8.2f dB   %8.2f dB\n",
               N, s1, th, s2, th - 20.0);
    }
    ap_size(52, 12);
    ap_stem(dev, 13, "SNR(measured) - (6.02N+1.76) [dB] for N = 4..16");
    ap_size(72, 20);                                  /* back to default */

    /* ---------------- c) jitter ---------------- */
    /* jitter alone (nbits = 0): measured SNR next to the formula        */
    printf("\nc) ideal sampling with Gaussian timing jitter\n");
    printf("  f [Hz]   sigma_j [us]   SNR meas [dB]   -20log10(2 pi f sj) [dB]\n");
    for (k = 0; k < 3; k++)                           /* each jitter     */
        for (i = 0; i < 6; i++) {                     /* each frequency  */
            double s = run_jitter(fj[i], sj[k], 0);
            double th = -20.0 * log10(2.0 * M_PI * fj[i] * sj[k]);
            printf("  %7.0f   %6.1f        %8.2f        %8.2f\n",
                   fj[i], sj[k] * 1e6, s, th);
        }

    /* ---------------- d) 12-bit ADC + jitter: ENOB ---------------- */
    /* ENOB: the N of an ideal ADC with the same SNR, (SNR-1.76)/6.02    */
    printf("\nd) 12-bit quantiser plus jitter: SNR and ENOB = (SNR-1.76)/6.02\n");
    printf("  f [Hz]   sigma_j [us]   SNR [dB]   ENOB [bit]\n");
    for (k = 0; k < 3; k++)
        for (i = 0; i < 6; i += (i == 0 ? 1 : 2)) {   /* 100, 1000, 6500, 20000 Hz */
            double s = run_jitter(fj[i], sj[k], 12);
            printf("  %7.0f   %6.1f      %7.2f     %5.2f\n",
                   fj[i], sj[k] * 1e6, s, (s - 1.76) / 6.02);
        }
    /* equal noise: -20 log10(2 pi f sj) = 6.02*12 + 1.76, solved for f  */
    printf("  frequency where jitter noise = 12-bit quantisation noise, "
           "sigma_j = 1 us: %.1f Hz\n",
           pow(10.0, -(6.02 * 12 + 1.76) / 20.0) / (2.0 * M_PI * 1e-6));
    free(x); free(y);
}

/* ---- Arduino entry points: the program runs ONCE in setup() ------------ */
void setup()
{
    Serial.begin(115200);    /* open the Serial Monitor connection        */
    delay(100);              /* let the UART settle                       */
    run();                   /* all tables                                */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
