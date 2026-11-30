/*
 * Sheet 3, Exercise 3.3 -- smoothing the RPM estimate
 * (REFERENCE SOLUTION, Arduino Uno + engine-sim chip)
 *
 *   eng:CRANK -> D2 (INT0)
 *
 * The ISR time-stamps every rising crank edge with Timer1 (0.5 us) and
 * pushes the tooth period and a gap flag into a FIFO. loop() forms the
 * per-tooth speed r[k] (gap handling selectable), and smooths it with
 *   - a moving average over N_MA samples (running integer sum)
 *   - an exponential smoother with ALPHA = 2/(N_MA+1)
 * Output:
 *   - one CSV line per revolution: rev,t_ms,rpm_raw,rpm_ma,rpm_ema
 *   - a capture block of NREC samples (NPRE before the trigger) whenever
 *     the raw speed jumps by more than TRIG_RPM between two teeth
 *     (click the rpm slider at a new position): k,raw,ma,ema,gap,
 *     followed by the step-response evaluation of both filters
 *     (50 % / 90 % points and ramp lag D = sum (1 - s[k]))
 *
 * ---------------------------------------------------------------------
 * How the program is organised -- data flow
 * ---------------------------------------------------------------------
 *   crank edge --> crank_isr() --FIFO--> loop() --> process() --> output
 *                  time stamp,           speed r,    MA + EMA,
 *                  period T, gap?        gap handling capture buffer
 *
 *   ISR:  must be short (it interrupts everything): only the time stamp,
 *         the period and the gap test, no floating point, no printing.
 *   FIFO: decouples the ISR (one call per tooth, every 0.33 ms at
 *         3000 rpm) from loop(), which is sometimes slow (Serial output).
 *   loop(): all the arithmetic; one sample per tooth = the "tooth domain".
 *
 * RAM is the limiting resource (the Uno has 2 KB): int16 instead of float
 * in the buffers, gap flags as single bits, constant strings with F().
 *
 * ---------------------------------------------------------------------
 * Solution map -- part (b) of Ex. 3.3, same steps as in
 * sheet03_rpmoffline (a)
 * ---------------------------------------------------------------------
 *  1. loop():          r = 2e6 / T rpm, gap: x3 (mode >= 1), rep = 3
 *                      (mode 2), selected at compile time with #if
 *  2. process():       integer running sum + ring buffer, EMA
 *  3. step_metrics():  normalised step response, k50, k90, D
 *  (c) no code: change GAP_MODE to 0 and 1, rebuild, compare.
 *  Experiment: start at 3000 rpm, then CLICK the rpm slider at 5000
 *  (a jump > TRIG_RPM starts a capture).
 */
#define N_MA      16                /* moving-average length (<= 64)        */
#define GAP_MODE  2                 /* 0 naive, 1 one sample, 2 three samples */
                                    /* (#define, so #if GAP_MODE works)     */
#define TRIG_RPM  150.0f          /* trigger: jump between two teeth  */
#define NREC      128               /* capture length (samples)             */
#define NPRE      32                /* of which before the trigger          */

const float ALPHA = 2.0f / (N_MA + 1); /* EMA "equivalent" to MA_N (Ex. 3.1 c) */
const byte CRANK_PIN = 2;           /* D2 = external interrupt INT0         */

/* ---- ISR -> loop FIFO ------------------------------------------------- */
/* Ring buffer with one writer (ISR) and one reader (loop): no locking
   needed, because each index is written by one side only and an 8-bit
   index is read/written atomically on the AVR. "volatile": the variable
   changes outside the normal program flow, the compiler must re-read it. */
#define FIFO_N 32                   /* power of two */
                                    /* -> "& (FIFO_N-1)" instead of "%"     */
volatile uint16_t fifo_T[FIFO_N];   /* tooth periods in Timer1 ticks        */
volatile uint8_t  fifo_gap[FIFO_N]; /* 1 = this period is the gap           */
volatile uint8_t  fifo_wr = 0;      /* write index (ISR only)               */
uint8_t fifo_rd = 0;                /* read index (loop only)               */
volatile uint16_t t_last, T_prev = 0; /* last time stamp, last period       */
volatile bool have_edge = false;    /* false until the first edge was seen  */

/* Interrupt service routine: called on every rising crank edge. */
void crank_isr(void)
{
    uint16_t now = TCNT1;           /* time stamp: Timer1 count, 0.5 us     */
    uint16_t T = now - t_last;      /* period; unsigned 16-bit arithmetic   */
                                    /* is correct across the timer wrap     */
                                    /* (every 32.8 ms) as long as T < 32 ms */
    t_last = now;                   /* reference for the next edge          */
    if (!have_edge) { have_edge = true; return; }  /* 1st edge: no period yet */
    bool gap = (T_prev != 0) && (T > 2 * T_prev);  /* gap ~ 3 T: clear test */
    T_prev = T;                     /* reference for the next gap test      */
    fifo_T[fifo_wr] = T;            /* push period ...                      */
    fifo_gap[fifo_wr] = gap;        /* ... and gap flag                     */
    fifo_wr = (fifo_wr + 1) & (FIFO_N - 1);  /* advance, wrap at FIFO_N     */
}

/* ---- filters ------------------------------------------------------------ */
/* MA in integers: the running sum of int16 values is EXACT (no rounding
   drift as with a float running sum), and the Uno has no FPU, so integer
   additions are much faster than float ones. int32 for the sum, because
   16 x 8000 rpm does not fit into int16.                                */
int16_t ma_buf[N_MA];               /* ring buffer: last N_MA speeds (rpm)  */
uint8_t ma_idx = 0;                 /* position of the oldest value         */
int32_t ma_sum = 0;                 /* running sum of ma_buf                */
float   ema = 0.0f;                 /* EMA state y[k-1]                     */
bool    filt_init = false;          /* filters pre-loaded yet?              */

/* ---- capture buffer (ring, NREC records) ---------------------------------- */
/* Records continuously; on a trigger it records NREC-NPRE more samples and
   then freezes ("dump"), so it holds NPRE samples before and the rest
   after the jump -- like the pre-trigger of an oscilloscope.             */
int16_t rec_raw[NREC], rec_ma[NREC], rec_ema[NREC];   /* 3 x 256 bytes      */
uint8_t rec_gap[NREC / 8];          /* gap flags, 1 bit per record          */
uint8_t rec_w = 0;                  /* write index = oldest record          */
int16_t post = -1;                  /* samples still to record after trigger */
                                    /* (-1 = no trigger pending)            */
uint16_t holdoff = 0;               /* samples to wait before re-arming     */
bool    dump = false;               /* capture complete -> print it in loop */

float last_ma;                      /* latest MA output (for the CSV line)  */
float r_prev = 0.0f;               /* last non-gap raw value (trigger)  */

/* process(): one speed sample in -> filters -> capture.
   Called once per tooth (or 3x for the gap in GAP_MODE 2).              */
void process(float r, bool gap)
{
    int16_t ri = (int16_t)(r + 0.5f);          /* rpm rounded to integer   */
    if (!filt_init) {                          /* pre-load with first value */
        /* Without pre-loading, the filters would start at 0 rpm and need
           N_MA samples (MA) or longer (EMA) to climb to the real speed: a
           start-up transient that has nothing to do with the engine.    */
        for (uint8_t i = 0; i < N_MA; i++) ma_buf[i] = ri;
        ma_sum = (int32_t)ri * N_MA;           /* consistent with ma_buf   */
        ema = r;
        filt_init = true;
    }
    /* moving average: running sum, add newest, subtract oldest */
    ma_sum += ri - ma_buf[ma_idx];             /* ma_buf[ma_idx] = oldest */
    ma_buf[ma_idx] = ri;                       /* newest replaces it      */
    if (++ma_idx >= N_MA) ma_idx = 0;          /* advance the ring        */
    float ma = (float)ma_sum / N_MA;           /* float: no truncation    */
    /* exponential smoother */
    ema += ALPHA * (r - ema);                  /* = (1-ALPHA) ema + ALPHA r */

    last_ma = ma;                              /* for the CSV line in loop */

    /* capture ring buffer */
    if (!dump) {                               /* frozen while printing    */
        rec_raw[rec_w] = ri;                   /* store raw, MA, EMA ...   */
        rec_ma[rec_w]  = (int16_t)(ma + 0.5f);
        rec_ema[rec_w] = (int16_t)(ema + 0.5f);
        /* ... and the gap flag as bit (rec_w & 7) of byte rec_w / 8      */
        if (gap) rec_gap[rec_w >> 3] |= (1 << (rec_w & 7));
        else     rec_gap[rec_w >> 3] &= ~(1 << (rec_w & 7));
        rec_w = (rec_w + 1) % NREC;            /* advance the ring         */
        if (holdoff) holdoff--;                /* count down the dead time */
        if (!gap) {                          /* trigger on a speed jump */
            /* Gap samples are excluded: in GAP_MODE 0 the gap itself is a
               "jump" of -2/3 of the speed and would trigger every rev.  */
            if (post < 0 && holdoff == 0 && r_prev > 0.0f &&
                fabs(r - r_prev) > TRIG_RPM)
                post = NREC - NPRE;            /* record the rest, then stop */
            r_prev = r;                        /* previous normal sample   */
        }
        if (post > 0 && --post == 0) { dump = true; post = -1; }  /* full */
    }
}

/* ---- step-response evaluation of a capture ------------------------------- */
/* rec[] is the ring buffer, record i (oldest = 0) is rec[(rec_w + i) % NREC],
   the trigger is at i = NPRE. Normalised step response
     s[k] = (y[NPRE + k] - base) / (final - base),  k = 0 .. NREC-NPRE-1
   base = mean of the NPRE pre-trigger samples, final = mean of the last 36. */
/* Why normalise: the slider step has an arbitrary height (3000 -> 5000 or
   5000 -> 2000 ...). Scaling to 0..1 gives the unit step response s[k]
   of Ex. 3.1, directly comparable with the theory. Means instead of
   single samples: the raw speed carries ripple and quantisation noise.
   const __FlashStringHelper *: the filter name is an F("...") string in
   flash memory (saves RAM).                                             */
#define NFIN 36                    /* samples for the final value          */
void step_metrics(const __FlashStringHelper *name, const int16_t *rec)
{
    float base = 0.0f, fin = 0.0f, D = 0.0f;   /* D = sum (1 - s)          */
    int16_t k50 = -1, k90 = -1, i;             /* -1 = level not reached   */
    for (i = 0; i < NPRE; i++) base += rec[(rec_w + i) % NREC];  /* before */
    base /= NPRE;
    for (i = NREC - NFIN; i < NREC; i++) fin += rec[(rec_w + i) % NREC]; /* end */
    fin /= NFIN;
    for (i = NPRE; i < NREC; i++) {            /* k = i - NPRE = 0, 1, ... */
        float s = (rec[(rec_w + i) % NREC] - base) / (fin - base);
        if (k50 < 0 && s >= 0.5f) k50 = i - NPRE;   /* first 50 % crossing */
        if (k90 < 0 && s >= 0.9f) k90 = i - NPRE;   /* first 90 % crossing */
        D += 1.0f - s;                         /* ramp lag, Ex. 3.1 c)     */
    }
    Serial.print(F("# "));        Serial.print(name);   /* "#": not CSV    */
    Serial.print(F(": base "));   Serial.print(base, 1);
    Serial.print(F(", final "));  Serial.print(fin, 1);
    Serial.print(F(", 50% at k = ")); Serial.print(k50);
    Serial.print(F(", 90% at k = ")); Serial.print(k90);
    Serial.print(F(", D = sum(1-s) = ")); Serial.print(D, 2);
    Serial.println(F(" samples"));
}

/* ---- setup(): hardware initialisation ------------------------------------ */
void setup()
{
    Serial.begin(115200);
    pinMode(CRANK_PIN, INPUT);
    /* Timer1 as a free-running 16-bit counter: normal mode (TCCR1A = 0),
       prescaler 8 (CS11): 16 MHz / 8 = 2 MHz -> one tick = 0.5 us.
       No timer interrupts (TIMSK1 = 0): we only read TCNT1 in the ISR.   */
    TCCR1A = 0;                 /* Timer1 free running, prescaler 8: 0.5 us */
    TCCR1B = _BV(CS11);
    TIMSK1 = 0;
    /* crank_isr() on every rising edge of D2 */
    attachInterrupt(digitalPinToInterrupt(CRANK_PIN), crank_isr, RISING);
    Serial.println("rev,t_ms,rpm_raw,rpm_ma,rpm_ema");   /* CSV header     */
    holdoff = 2 * NREC;         /* no trigger before the buffer is full and */
                                /* the filters have settled                 */
}

/* ---- loop(): empties the FIFO, one tooth at a time --------------------------- */
void loop()
{
    static uint32_t rev = 0;           /* revolution counter (CSV column)  */
    static bool synced = false;        /* first gap seen?                  */

    while (fifo_rd != fifo_wr) {       /* as long as the FIFO is not empty */
        uint16_t T = fifo_T[fifo_rd];  /* pop the oldest period ...        */
        bool gap = fifo_gap[fifo_rd];  /* ... and its gap flag             */
        fifo_rd = (fifo_rd + 1) & (FIFO_N - 1);
        if (gap) synced = true;        /* sync on the gap = known position */
        if (!synced) continue;         /* ignore teeth before the 1st gap  */

        /* per-tooth speed: rpm = 1 / T[s] = 2e6 / T[ticks] */
        /* (one tooth = 6 deg = 1/60 rev: rpm = 60 / (60 T[s]) = 1/T[s];
           T[s] = T * 0.5 us)                                             */
        float r = 2.0e6f / T;
        uint8_t rep = 1;               /* how often r enters the filters   */
        /* gap handling, chosen at compile time (no cost in the loop):
           the gap spans 18 deg = 3 teeth, its 1/T is 3x too small       */
#if GAP_MODE >= 1
        if (gap) r *= 3.0f;                    /* gap spans 18 deg */
#endif
#if GAP_MODE == 2
        if (gap) rep = 3;                      /* one sample per 6 deg */
#endif
        for (uint8_t i = 0; i < rep; i++) process(r, gap);

        if (gap && !dump) {                    /* once per revolution */
            /* print at the gap: one line per revolution is enough to see
               the trend and keeps the UART load low                     */
            Serial.print(rev++);       Serial.print(',');
            Serial.print(millis());    Serial.print(',');
            Serial.print(r_prev, 1);   Serial.print(',');  /* raw (no gap) */
            Serial.print(last_ma, 1);  Serial.print(',');
            Serial.println(ema, 1);
        }
    }

    if (dump) {                        /* a capture is complete: print it  */
        Serial.println("# capture: k,raw,ma,ema,gap (k = 0: trigger)");
        for (int16_t i = 0; i < NREC; i++) {
            uint8_t j = (rec_w + i) % NREC;    /* oldest first */
            Serial.print(i - NPRE);       Serial.print(',');  /* k, 0 = trigger */
            Serial.print(rec_raw[j]);     Serial.print(',');
            Serial.print(rec_ma[j]);      Serial.print(',');
            Serial.print(rec_ema[j]);     Serial.print(',');
            Serial.println((rec_gap[j >> 3] >> (j & 7)) & 1); /* gap bit   */
        }
        Serial.println("# end of capture");
        step_metrics(F("MA "), rec_ma);    /* evaluation of both filters  */
        step_metrics(F("EMA"), rec_ema);
        /* the FIFO overflowed while printing: drop it and re-arm */
        /* (~2.5 KB of text take ~0.2 s; meanwhile hundreds of teeth
           arrived and the 32-entry FIFO wrapped around -> the content is
           garbage. Clear it with interrupts off, so the ISR cannot write
           in between, and start again with the next gap.)               */
        noInterrupts();
        fifo_rd = fifo_wr;
        interrupts();
        synced = false;
        holdoff = 2 * NREC;            /* refill the buffer before re-arming */
        dump = false;                  /* recording resumes                */
    }
}
