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
 * The hardware: ESP32 (here only as a computer, its ADC is not used)
 * ---------------------------------------------------------------------
 *  CPU      32-bit Xtensa LX6, 240 MHz, two cores (the Arduino sketch
 *           runs on one of them). It has a hardware floating-point unit
 *           for float (32 bit) ONLY: every double (64 bit) operation is
 *           emulated in software and is many times slower. double is
 *           still used for the sums and the sine arguments because its
 *           ~16 digits make the measurement itself error-free.
 *  RAM      520 KB SRAM in total, of which roughly 300 KB are free as
 *           heap for malloc(). Statically allocated arrays share a
 *           smaller region fixed at link time, and local arrays live on
 *           the stack of the Arduino task (only 8 KB!) -- so big sample
 *           arrays are taken from the heap at run time.
 *  int      32 bit (also long). Contrast: on the Uno int has 16 bit.
 *  ADC      (for comparison with Ex. 4.1/4.2) 12-bit SAR converter,
 *           input range ~0..3.3 V with the default 11 dB attenuation;
 *           noticeably nonlinear near both ends of the range. This
 *           program models an IDEAL quantiser instead, so that only the
 *           effect of the bit number N is seen.
 *  Output   printf() writes to stdout, which the ESP32 Arduino core sends
 *           to UART0 -- the same port as Serial, i.e. the Serial Monitor.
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
 * This is a SIMULATION: unlike a real ADC we know the exact input, so
 * the error can be computed sample by sample.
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
                             /* ("..." = look in the sketch folder first) */

/* ---------------- configuration -------------------------------------
   Compile-time constants (#define: no RAM, replaced by the compiler).
   Written as 50000.0 (not 50000) so that n / FS is a floating-point
   division -- n / 50000 with integers would always give 0.            */
#define FS   50000.0       /* sampling rate, Hz                         */
#define NS   10000         /* number of samples (0.2 s)                 */
                           /* (~247 periods of F0: the SNR is averaged  */
                           /*  over many periods and error values)      */
#define F0   1234.5        /* test frequency, not commensurate with FS  */
                           /* (otherwise the error repeats periodically */
                           /*  and is not "noise" -- see Ex. 4.2 d)     */

/* ---------------- small Gaussian random generator ------------------ */
/* xorshift32: tiny, fast, the same sequence on every platform (fixed
   seed) -> reproducible results.                                       */
/* Why our own generator instead of rand(): rand() differs between C
   libraries (PC, ESP32), so the numbers in the solution could not be
   reproduced. With a fixed seed every run -- in Wokwi, on a PC, on
   another student's machine -- produces exactly the same jitter values
   and therefore exactly the same table.
   "static" at file level: the name is private to this file.          */
static unsigned int rng = 2463534242u;      /* state = seed             */
                                            /* (32 bit unsigned: the    */
                                            /*  shifts must not see a   */
                                            /*  sign bit; seed != 0,    */
                                            /*  0 would stay 0 forever) */

/* urand(): uniform random number in the open interval (0, 1).
   Output: double, mean 0.5. Side effect: advances the state rng.
   DSP idea: a pseudo-random sequence -- deterministic, but statistically
   white and uniform; xorshift32 runs through all 2^32 - 1 non-zero
   states before it repeats.                                           */
static double urand(void)                   /* uniform in (0,1) */
{
    /* three shift-XOR steps scramble the bits of the state (Marsaglia's
       constants 13, 17, 5 give the maximal period)                      */
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;   /* xorshift  */
    /* top 24 bits, +0.5: never exactly 0 or 1 (log(0) in grand()!)     */
    /* (rng >> 8) = 0 .. 2^24 - 1; divided by 2^24 = 16777216 -> [0, 1);
       the +0.5 shifts it to the open interval (0, 1)                    */
    return ((rng >> 8) + 0.5) / 16777216.0;
}

/* grand(): standard normal random number N(0, 1) (Gaussian, mean 0,
   standard deviation 1). Output: double. Uses two urand() values.
   DSP idea: the Box-Muller transform turns two independent uniform
   numbers u1, u2 into a Gaussian one: sqrt(-2 ln u1) is the (Rayleigh
   distributed) radius, 2 pi u2 a uniform angle; the projection of this
   random point onto one axis is N(0, 1). (The second, independent value
   sqrt(-2 ln u1) sin(2 pi u2) is simply discarded here.)
   Multiplied by sigma_j it gives one jitter value delta_n.            */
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
/* Inputs:  x      input value (full scale -1 .. 1, like a voltage
                   normalised to the ADC range)
            nbits  resolution N in bits (4 .. 16)
   Output:  the quantised value q * delta (same units as x).
   DSP idea: this is the model of an ideal ADC followed by an ideal DAC:
   the error y - x is the quantisation error whose statistics Ex. 4.1
   derives. Embedded concept: integer code q as the ADC delivers it,
   plus the step size that converts code -> physical value.            */
static double quantise(double x, int nbits)
{
    /* step size: full-scale range 2 divided into 2^N steps; 1L << nbits
       = 2^N as an integer (shift a 1 left by nbits places), converted
       to double for the division                                        */
    double delta = 2.0 / (double)(1L << nbits);        /* step size       */
    /* x / delta = position in steps; floor(. + 0.5) = nearest integer.
       A plain cast would truncate towards zero ((long)(-2.7) = -2).    */
    long q = (long)floor(x / delta + 0.5);              /* nearest code    */
                     /* (floor(.. + 0.5) rounds correctly also for x < 0) */
    /* the 2^N codes of an N-bit two's-complement ADC                    */
    long qmax = (1L << (nbits - 1)) - 1, qmin = -(1L << (nbits - 1));
    /* clipping (saturation): a real ADC outputs its largest/smallest
       code for inputs beyond the range                                  */
    if (q > qmax) q = qmax;                             /* clip: only 2^N  */
    if (q < qmin) q = qmin;                             /* codes exist     */
    return q * delta;                                   /* code -> value   */
}

/* SNR in dB of x (reference) and its distorted version y */
/* SNR = 10 log10(signal power / error power); the sums replace the
   means (both have the same number of terms, n cancels).              */
/* Inputs:  x  reference samples (ideal), y  distorted samples,
            n  number of samples. "const float *": the function only
            reads the arrays (the compiler checks that).
   Output:  SNR in dB (double).
   DSP idea: signal power = mean of x^2 (the sine has zero mean), error
   (noise) power = mean of e^2 with e = y - x. The power ratio in dB uses
   10 log10 (power), not 20 log10 (that is for amplitudes).            */
static double snr_db(const float *x, const float *y, int n)
{
    /* running sums in double: a float sum of 10^4 terms would lose
       several of its 7 digits                                           */
    double ps = 0.0, pe = 0.0;            /* signal and error power (sums) */
    int i;                                /* sample index                  */
    for (i = 0; i < n; i++) {
        /* (double) converts BEFORE the subtraction: the tiny difference
           of two floats is formed without extra rounding                */
        double e = (double)y[i] - x[i];   /* error of sample i             */
        ps += (double)x[i] * x[i];        /* sum x^2                       */
        pe += e * e;                      /* sum e^2                       */
    }
    /* 10 log10 of the POWER ratio (both sums have n terms: the 1/n of
       the means cancels)                                                */
    return 10.0 * log10(ps / pe);         /* power ratio in dB             */
}

/* The two sample arrays: pointers only here, the memory is allocated in
   run() with malloc() (2 x 10000 x 4 bytes = 80 KB). float (4 bytes)
   instead of double (8 bytes) halves the RAM need. File-level "static":
   shared by run_quant(), run_jitter() and run() without passing them.   */
static float *x, *y;                         /* NS samples each (heap) */
                                             /* x = ideal, y = distorted */

/* quantised sine of amplitude A: returns measured SNR */
/* Inputs:  A      amplitude of the test sine (1 = full scale)
            nbits  quantiser resolution N
   Output:  measured SNR in dB.
   One measurement of parts a/b: generate NS samples of the ideal sine,
   quantise each one, compare.                                          */
static double run_quant(double A, int nbits)
{
    int n;                                    /* sample index 0..NS-1   */
    for (n = 0; n < NS; n++) {
        /* ideal sample of the sine (phase 0.3 rad: arbitrary start)    */
        /* x[n] = A sin(2 pi F0 n / FS + phi): the sine sampled at the
           instants n / FS. Computed in double, stored as float (cast).  */
        x[n] = (float)(A * sin(2.0 * M_PI * F0 * n / FS + 0.3));
        /* quantise the STORED float value, so that x and y differ only
           by the quantisation (not by the float rounding of x)          */
        y[n] = (float)quantise(x[n], nbits);      /* the same, quantised */
    }
    return snr_db(x, y, NS);                  /* compare y with x       */
}

/* jittered sampling of a sine with frequency f, jitter std sj (s);
   if nbits > 0 the jittered sample is also quantised */
/* The reference x[n] is the sine at the IDEAL instant n/FS; y[n] is the
   value the ADC really gets, at a slightly wrong instant.              */
/* Inputs:  f      sine frequency, Hz
            sj     standard deviation sigma_j of the timing error, s
            nbits  0: no quantisation (part c), > 0: plus an N-bit
                   quantiser (part d)
   Output:  measured SNR in dB.
   DSP idea: the ADC believes it sampled at t_n = n / FS, but the real
   instant was t_n + delta_n. Every sample therefore carries an error
   that depends on how fast the signal changes at that moment.
   Each delta_n is a new, independent random number (white jitter).    */
static double run_jitter(double f, double sj, int nbits)
{
    double A = 0.999, v;                      /* just below full scale  */
                                              /* (v: the sample the ADC */
                                              /*  really delivers)      */
    int n;                                    /* sample index           */
    for (n = 0; n < NS; n++) {
        double t = n / FS;                    /* ideal sampling instant */
        x[n] = (float)(A * sin(2.0 * M_PI * f * t + 0.3));     /* ideal  */
        /* the value the ADC really gets: the same sine at the jittered
           instant t + delta_n, delta_n ~ N(0, sj^2)                      */
        /* (sj * grand() scales the standard normal number to the jitter
           std; v stays double -- the jitter error is tiny compared with
           the sample value)                                              */
        v = A * sin(2.0 * M_PI * f * (t + sj * grand()) + 0.3);
        /* part d: the jittered value then also goes through the ADC
           quantiser -- both errors add up                               */
        if (nbits > 0) v = quantise(v, nbits);  /* part d: plus ADC     */
        y[n] = (float)v;                      /* store as float         */
    }
    return snr_db(x, y, NS);                  /* compare y with x       */
}

/* ---------------- run(): the tables of a) .. d) ---------------------- */
/* Purpose: allocate the arrays, run all measurements, print the tables
   and the plot, free the memory.
   "static" local variables: they live in static memory, not on the
   small stack, and the const tables are set up once by the compiler.  */
static void run(void)
{
    static double dev[13];                    /* SNR deviations, N=4..16 */
    static const double fj[] = {100, 1000, 3000, 6500, 10500, 20000};  /* Hz */
                                              /* (6500, 10500: knock modes) */
    static const double sj[] = {0.1e-6, 1e-6, 4e-6};   /* jitter std, s  */
    int i, k;                                 /* loop counters          */

    /* 2 x 40 KB: on the heap, the static RAM of the ESP32 is limited    */
    /* malloc() returns a pointer to n bytes of free heap, or NULL if
       there is not enough; sizeof(float) = 4. The cast (float *) is
       needed because a .ino file is compiled as C++.                    */
    x = (float *)malloc(NS * sizeof(float));
    y = (float *)malloc(NS * sizeof(float));
    /* never use a NULL pointer: writing through it crashes the ESP32
       (it reboots with a "Guru Meditation Error")                       */
    if (!x || !y) { printf("out of memory\n"); return; }

    /* ---------------- a) + b) quantisation ---------------- */
    /* For every N: one full-scale and one -20 dBFS measurement, next to
       the 6.02 N + 1.76 rule. printf formats: %d integer, %.1f / %.0f
       floating point with 1 / 0 decimals, %8.2f = 8 characters wide with
       2 decimals (right aligned -> the columns line up).               */
    printf("a/b) quantised sine, f0 = %.1f Hz, fs = %.0f Hz, %d samples\n",
           F0, FS, NS);
    printf("  N   SNR(full scale)  6.02N+1.76   SNR(-20 dBFS)  expected\n");
    for (i = 0; i < 13; i++) {
        int N = 4 + i;                                /* N = 4 .. 16     */
        /* the step size is needed here to set the amplitude            */
        double delta = 2.0 / (double)(1L << N);       /* step size       */
        /* the largest code is +1 - delta: a sine of amplitude
           1 - delta/2 just reaches it without being clipped             */
        double s1 = run_quant(1.0 - delta / 2, N);   /* full scale, no clip */
        double s2 = run_quant(0.1, N);                /* -20 dBFS        */
                                          /* (20 log10(0.1) = -20 dB)   */
        double th = 6.02 * N + 1.76;                  /* the rule        */
        dev[i] = s1 - th;                             /* for the plot    */
        /* -20 dBFS: signal power 1/100 -> 20 dB less SNR expected       */
        printf(" %2d   %8.2f dB     %8.2f dB    %8.2f dB   %8.2f dB\n",
               N, s1, th, s2, th - 20.0);
    }
    /* stem plot of the deviation measured - rule over N, 52 x 12 chars */
    ap_size(52, 12);
    ap_stem(dev, 13, "SNR(measured) - (6.02N+1.76) [dB] for N = 4..16");
    ap_size(72, 20);                                  /* back to default */

    /* ---------------- c) jitter ---------------- */
    /* jitter alone (nbits = 0): measured SNR next to the formula        */
    /* Two nested loops: 3 jitter values x 6 frequencies = 18 rows.
       sj[k] * 1e6 prints the jitter in us instead of s.                 */
    printf("\nc) ideal sampling with Gaussian timing jitter\n");
    printf("  f [Hz]   sigma_j [us]   SNR meas [dB]   -20log10(2 pi f sj) [dB]\n");
    for (k = 0; k < 3; k++)                           /* each jitter     */
        for (i = 0; i < 6; i++) {                     /* each frequency  */
            double s = run_jitter(fj[i], sj[k], 0);   /* measured        */
            double th = -20.0 * log10(2.0 * M_PI * fj[i] * sj[k]);
                                                      /* formula of 4.1e */
            printf("  %7.0f   %6.1f        %8.2f        %8.2f\n",
                   fj[i], sj[k] * 1e6, s, th);
        }

    /* ---------------- d) 12-bit ADC + jitter: ENOB ---------------- */
    /* ENOB: the N of an ideal ADC with the same SNR, (SNR-1.76)/6.02    */
    /* (the 6.02 N + 1.76 rule solved for N)                             */
    printf("\nd) 12-bit quantiser plus jitter: SNR and ENOB = (SNR-1.76)/6.02\n");
    printf("  f [Hz]   sigma_j [us]   SNR [dB]   ENOB [bit]\n");
    for (k = 0; k < 3; k++)
        /* i = 0, 1, 3, 5: a subset of the frequency table              */
        for (i = 0; i < 6; i += (i == 0 ? 1 : 2)) {   /* 100, 1000, 6500, 20000 Hz */
            double s = run_jitter(fj[i], sj[k], 12);  /* jitter + 12 bit */
            printf("  %7.0f   %6.1f      %7.2f     %5.2f\n",
                   fj[i], sj[k] * 1e6, s, (s - 1.76) / 6.02);
        }
    /* equal noise: -20 log10(2 pi f sj) = 6.02*12 + 1.76, solved for f  */
    /* (pow(10, x) = 10^x; two string literals next to each other are
       joined by the compiler into one format string)                    */
    printf("  frequency where jitter noise = 12-bit quantisation noise, "
           "sigma_j = 1 us: %.1f Hz\n",
           pow(10.0, -(6.02 * 12 + 1.76) / 20.0) / (2.0 * M_PI * 1e-6));
    /* give the heap memory back (good practice; here the program ends
       anyway, but a repeated run() would otherwise leak 80 KB per call) */
    free(x); free(y);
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
    run();                   /* all tables                                */
    printf("\ndone.\n");     /* end marker                                */
}

void loop() {}               /* nothing to do afterwards                  */
                             /* (must exist: the Arduino core calls it)   */
