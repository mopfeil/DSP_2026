/*
 * Sheet 4, Exercise 4.2 -- Timer-driven ADC sampling (Arduino Uno)
 * (REFERENCE SOLUTION)
 *
 * Timer1 in CTC mode triggers an interrupt every 1/FS_HZ seconds. The ISR
 * samples the KNOCK output of the engine-sim chip (A1) into a RAM buffer.
 *   pin 8  toggles at every sample        -> logic analyzer D0
 *   pin 9  HIGH while the ISR is running  -> logic analyzer D1
 *   pin 2  (INT0) TDC pulses of the chip; the next sample is flagged
 * After NBUF samples the timer is stopped and the block is printed as CSV
 * "n,adc,tdc", followed by summary lines starting with '#':
 *   - potentiometer (A0) reading (a slow signal, read once per block)
 *   - standard deviation of the knock signal in a "quiet window"
 *     140..175 deg after each TDC (only sensor noise there)
 *
 * ---------------------------------------------------------------------
 * The hardware: ATmega328P on the Arduino Uno
 * ---------------------------------------------------------------------
 *  CPU      8-bit AVR, 16 MHz, no floating-point unit (float arithmetic
 *           is emulated in software and costs tens of clock cycles per
 *           operation). On the AVR, "double" is the same 32-bit type as
 *           "float". An "int" has only 16 bits (-32768 .. 32767).
 *  RAM      2 KB SRAM for ALL variables, the stack and the Serial
 *           buffers -- this is why the sample buffer is small and why
 *           constant strings are kept in flash with F("...").
 *  ADC      ONE 10-bit successive-approximation (SAR) converter with an
 *           input multiplexer in front of it: A0..A5 share the same
 *           converter, only one input can be converted at a time.
 *           Reference = 5 V supply, so 1 LSB = 5 V / 1024 = 4.88 mV and
 *           the code is floor(V_in * 1024 / 5 V), 0 .. 1023.
 *           A SAR ADC finds the code bit by bit (MSB first, one
 *           comparison per bit), which needs a slow ADC clock: the Arduino
 *           core sets 16 MHz / 128 = 125 kHz (the converter needs 50..200
 *           kHz for full 10-bit accuracy). One conversion takes 13 ADC
 *           clock cycles (sample-and-hold + 10 bit decisions + overhead)
 *           = 13 / 125 kHz = 104 us. analogRead() starts a conversion and
 *           waits ("busy waiting") until it is finished.
 *  Timers   Timer0 (8 bit): used by the Arduino core for millis(),
 *           micros(), delay() -- its interrupt keeps running in the
 *           background. Timer1 (16 bit): free, used here as the sampling
 *           clock. Timer2 (8 bit): free here.
 *  INT0     external interrupt on pin 2 (edge-triggered).
 *
 * ---------------------------------------------------------------------
 * How the program is organised
 * ---------------------------------------------------------------------
 * Record first, print afterwards: 5000 samples/s as CSV lines would need
 * ~50 kchar/s, the UART manages ~11.5 kchar/s. So one block of NBUF
 * samples is recorded into RAM by the timer interrupt, then the timer is
 * stopped and the block is printed at leisure -- the usual pattern for
 * fast signals on a small microcontroller.
 *
 *   ISR(TIMER1_COMPA_vect)  one sample per timer period          <- (b)
 *   on_tdc()                INT0: remembers "a TDC happened"
 *   timer1_start()          Timer1 = the sampling clock          <- (a)
 *   loop()                  record a block -> print -> statistics <- (c)
 *
 * Why a timer interrupt and not a micros() loop: the hardware timer
 * fixes the sampling instants independently of what the CPU is doing --
 * no jitter from the loop code (see Ex. 4.3 for what jitter costs).
 *
 * Interrupt basics used below (AVR):
 *  - An interrupt service routine (ISR) is a function the HARDWARE calls
 *    when an event occurs (timer match, pin edge). The main program is
 *    paused at an arbitrary instruction and resumes afterwards.
 *  - While an ISR runs, all other interrupts are held back (the AVR
 *    clears the global interrupt flag on entry); they are served after
 *    it returns. Rule: keep ISRs short, never print from an ISR.
 *  - Variables shared between an ISR and the main program must be
 *    "volatile" (see below).
 *
 * ---------------------------------------------------------------------
 * Solution map
 * ---------------------------------------------------------------------
 *  (a) timer1_start(): TCCR1B = WGM12 | CS11, OCR1A = F_CPU/8/FS_HZ - 1
 *      = 399.
 *  (b) ISR: pin 9 HIGH, toggle pin 8, analogRead(A1), TDC flag in bit
 *      15, pin 9 LOW as the last statement.
 *  (c) loop(): i0 = ceil(140 * spd), i1 = floor(175 * spd).
 *  (d) no code: potentiometer, read the code several times.
 */

/* ---------------- configuration ---------------------------------------
   #define creates compile-time constants: no RAM is used, the compiler
   inserts the value wherever the name appears. The suffix UL makes
   FS_HZ an "unsigned long" (32 bit), so expressions like F_CPU / FS_HZ
   are computed in 32 bit and cannot overflow the 16-bit int of the AVR. */
#define FS_HZ    5000UL       /* sampling rate, Hz                         */
#define NBUF     400          /* samples per block (800 bytes of 2 KB RAM)  */
                              /* = 80 ms = 4 revolutions at 3000 rpm        */
#define RPM_NOM  3000.0       /* engine speed set with the chip slider      */
                              /* (only used for the quiet-window position)  */
                              /* if you move the rpm slider, change this    */
                              /* too, otherwise the window is misplaced     */
#define QW_DEG0  140.0        /* quiet window after TDC, degrees            */
#define QW_DEG1  175.0        /* (combustion over, next TDC not yet near)   */

/* ---------------- variables shared with the interrupts ----------------
   Shared between the ISRs and loop() -> volatile: the compiler must not
   keep copies in registers, every access goes to RAM.
   Why this matters: loop() waits in "while (!done) {}". Without volatile
   the optimiser sees that nothing inside the loop changes "done", reads
   it once into a register and waits forever -- it does not know that an
   interrupt writes it behind its back.
   Atomicity: the AVR is an 8-bit CPU, so reading a 16-bit variable takes
   two instructions. If an ISR changed it between the two, the main
   program would see half old, half new bytes. This sketch avoids the
   problem by design: loop() reads buf[] and nbuf only while the timer
   interrupt is switched off, and "done" / "tdc_seen" are single bytes
   (one instruction, always consistent). Otherwise one would copy such
   variables inside noInterrupts() ... interrupts().                      */
volatile uint16_t buf[NBUF];  /* bit 15 = TDC flag, bits 0..9 = ADC code    */
                              /* (the flag in the free top bit of the 10-bit */
                              /*  code: no second array, RAM is scarce)     */
                              /* uint16_t = exactly 16 bit unsigned (from   */
                              /* <stdint.h>): the smallest type that holds  */
                              /* a 10-bit code; 400 x 2 = 800 bytes         */
volatile uint16_t nbuf = 0;   /* number of samples recorded so far         */
                              /* (= index of the next free buffer entry;   */
                              /*  uint8_t would overflow at 255 < NBUF)    */
volatile bool done = false;   /* set by the ISR when the block is full      */
                              /* (the "mailbox" from the ISR to loop())    */
volatile uint8_t tdc_seen = 0; /* set by on_tdc(), cleared by the sample ISR */
                              /* (mailbox from the INT0 ISR to the timer   */
                              /*  ISR; one byte -> atomic)                 */

/* ---------------- on_tdc(): INT0 interrupt handler --------------------
   Purpose: remember that the chip's TDC output had a rising edge.
   Input:   none (called by the Arduino core's INT0 interrupt, registered
            with attachInterrupt() in setup()). Output: tdc_seen = 1.
   INT0 handler: only sets a flag (ISRs must be short). The next sample
   then carries the TDC mark -> TDC position with a resolution of one
   sample period (200 us = 3.6 deg at 3000 rpm).
   Why not read the ADC here: the timer ISR is the ONLY place where the
   ADC is used during recording -- one owner per resource, no conflicts,
   and the TDC mark is automatically aligned with the sample grid.       */
void on_tdc() { tdc_seen = 1; }

/* ---------------- Timer1 compare-match interrupt: one sample ---------- */
/* Called by the hardware each time TCNT1 reaches OCR1A (CTC mode resets
   TCNT1 to 0 at the same moment, so the next period starts by itself). */
/* Purpose: take ONE sample of the knock signal, attach the TDC mark and
            store it; stop the recording when the buffer is full.
   Input:   the voltage at A1 (0..5 V), tdc_seen.
   Output:  buf[nbuf] (10-bit code + flag), nbuf, done.
   DSP idea: the timer, not the software, defines the sampling instants
   t_n = n / FS_HZ. The ADC conversion is started a fixed, short time
   after the compare match (the ISR entry), so every sample sees the same
   delay -- a constant delay is harmless, a varying one is jitter.
   Embedded concepts:
   - ISR(vector) is an avr-libc macro: it places the address of this
     function in the interrupt vector table entry TIMER1_COMPA and makes
     the compiler save/restore all used registers and return with "reti"
     (which re-enables interrupts).
   - Inside an ISR, other interrupts wait (Timer0 for millis(), INT0 for
     the TDC pulse, the UART). A long ISR therefore delays them.
   - Debug pins: driving a pin at the start and the end of a code section
     makes its timing visible on the logic analyzer -- the standard way to
     measure execution time on a microcontroller.
   - Direct port access: pins 8..13 belong to port B (pin 8 = PB0,
     pin 9 = PB1). PORTB is the output register of port B, PINB its input
     register; on the ATmega328P, writing a 1 into a PINB bit toggles that
     pin. _BV(n) is the avr-libc macro (1 << n), a byte with only bit n
     set. "PORTB |= _BV(PB1)" compiles to a single "sbi" instruction.   */
ISR(TIMER1_COMPA_vect)
{
    /* debug pin 9 HIGH as the very FIRST statement: the D1 pulse starts
       as close as possible to the ISR entry                              */
    PORTB |= _BV(PB1);                  /* pin 9 HIGH: ISR busy            */
                                        /* (direct port access: ~0.1 us,   */
                                        /*  digitalWrite() takes ~4 us)    */
    /* pin 8 changes level at every sample: D0 is a square wave with
       period 2 T_s, every edge marks one sampling instant               */
    PINB = _BV(PB0);                    /* writing 1 to PINx toggles pin 8 */
    /* the sample itself: multiplexer to A1, start the conversion, wait
       13 ADC clocks (104 us) plus the analogRead() overhead; the result
       is the 10-bit code 0..1023 (bits 10..15 are 0)                     */
    uint16_t v = analogRead(A1);        /* ~112 us on the Uno              */
                                        /* (dominates the ISR duration)    */
    /* a TDC pulse since the last sample? -> mark this sample in the free
       bit 15 and consume the flag, so that one TDC marks one sample     */
    if (tdc_seen) { v |= 0x8000; tdc_seen = 0; }   /* TDC mark in bit 15 */
    /* store the sample; nbuf++ (post-increment) uses the old value as
       index, then advances it to the next free entry                    */
    buf[nbuf++] = v;                        /* store, advance the index   */
    /* buffer full: stop the sampling clock and tell loop() via "done".
       Without this check the next sample would be written behind the
       end of buf[] and overwrite other variables (no bounds checks in C) */
    if (nbuf >= NBUF) { TIMSK1 = 0; done = true; }   /* block complete     */
                                            /* TIMSK1 = 0: no more timer  */
                                            /* interrupts until restarted */
    /* debug pin 9 LOW: the width of the D1 pulse = duration of the ISR
       (only the compiler-generated register save/restore before the
       first and after the last statement is missing, a few us)          */
    PORTB &= ~_BV(PB1);                 /* pin 9 LOW                       */
                                        /* (last statement: the D1 pulse   */
                                        /*  covers the whole ISR)          */
}

/* ---------------- (a) Timer1: CTC mode, prescaler 8 ------------------- */
/* CTC = "clear timer on compare match": TCNT1 counts 0, 1, ..., OCR1A,
   then restarts at 0 and raises the interrupt. One period therefore has
   OCR1A + 1 timer ticks. Timer1 is a 16-bit timer: OCR1A <= 65535.
   Note: Timer1 normally drives the PWM of pins 9/10 (analogWrite); here
   it belongs to the sampling, pin 9 is used as a plain digital output.  */
/* Purpose: configure Timer1 as the sampling clock and start it.
   Input:   FS_HZ (compile time). Output: none; afterwards the ISR above
            is called FS_HZ times per second.
   DSP idea: the sampling period T_s = 1 / FS_HZ is produced by counting
   clock ticks: T_s = (OCR1A + 1) * prescaler / F_CPU. The crystal of the
   Uno makes this period very stable -- no software timing involved.
   Embedded concepts -- the Timer1 registers (ATmega328P data sheet,
   chapter "16-bit Timer/Counter1"):
     TCCR1A, TCCR1B  control registers: waveform generation mode (WGM
                     bits, here CTC), clock select (CS bits = prescaler;
                     CS = 0 means "no clock": the timer is stopped),
                     PWM output pins (COM bits)
     TCNT1           the 16-bit counter itself
     OCR1A           16-bit compare value (in CTC mode: the TOP value)
     TIFR1           interrupt flag register (OCF1A = "match happened")
     TIMSK1          interrupt mask register (OCIE1A = "call the ISR
                     on a match")
   Prescaler: divides the 16 MHz CPU clock before it reaches the counter
   (1, 8, 64, 256 or 1024). It trades resolution (tick length) for range
   (the counter has only 16 bits).
   F_CPU is predefined by the Arduino build (16000000UL on the Uno).
   Registers are written while interrupts are off: a 16-bit register is
   written in two byte accesses through a shared temporary register, and
   a half-configured timer must not fire an interrupt.                   */
void timer1_start()
{
    noInterrupts();                     /* no interrupt during the setup  */
                                        /* (clears the global interrupt */
                                        /*  flag, = cli instruction)    */
    TCCR1A = 0;                         /* no PWM outputs                  */
                                        /* (also clears WGM11/WGM10; the */
                                        /*  Arduino core set them for    */
                                        /*  analogWrite() during init)   */
    /* WGM12 = 1 (with WGM13..10 = 0100): CTC mode with TOP = OCR1A;
       CS11 = 1 (CS12..10 = 010): clock = F_CPU / 8. _BV(a) | _BV(b) sets
       both bits in one write.                                            */
    TCCR1B = _BV(WGM12) | _BV(CS11);    /* CTC (TOP = OCR1A), clk/8 = 2 MHz */
                                        /* (setting CS11 starts the timer) */
    /* (OCR1A + 1) ticks of 0.5 us = 1/FS_HZ -> OCR1A = F_CPU/8/FS_HZ - 1;
       computed by the compiler in 32-bit unsigned arithmetic (UL)       */
    OCR1A  = F_CPU / 8 / FS_HZ - 1;     /* 16e6/8/5000 - 1 = 399           */
                                        /* period = (OCR1A + 1) / 2 MHz    */
    TCNT1  = 0;                         /* start counting from 0           */
                                        /* (else the first period would  */
                                        /*  start at a random count)     */
    TIFR1  = _BV(OCF1A);                /* clear a pending flag            */
                                        /* (writing 1 clears it -- AVR rule) */
                                        /* (a stale flag from an earlier */
                                        /*  block would call the ISR at  */
                                        /*  once -> one too early sample) */
    TIMSK1 = _BV(OCIE1A);               /* enable compare-match interrupt  */
                                        /* (only OCIE1A: no overflow or  */
                                        /*  capture interrupts)          */
    interrupts();                       /* from now on the ISR runs        */
                                        /* (= sei instruction)           */
}

/* ---------------- setup(): pins and TDC interrupt --------------------- */
/* Purpose: one-time initialisation after reset (called once by the
   Arduino core before the first loop()).
   Embedded concepts: pinMode() configures the data direction register of
   a pin (DDRx); attachInterrupt() connects a function to an external
   interrupt pin. On the Uno only pins 2 (INT0) and 3 (INT1) have their
   own edge interrupt; digitalPinToInterrupt(2) translates the pin number
   into the interrupt number 0.                                           */
void setup()
{
    Serial.begin(115200);
    /* UART at 115200 baud: 10 bits per character (start + 8 data + stop)
       -> 11520 characters/s at most. Must match the Serial Monitor.      */
    pinMode(8, OUTPUT);                 /* debug pin: sampling instants    */
                                        /* (-> logic analyzer D0)        */
    pinMode(9, OUTPUT);                 /* debug pin: ISR busy             */
                                        /* (-> logic analyzer D1; the    */
                                        /*  direct port writes in the    */
                                        /*  ISR need OUTPUT mode first)  */
    pinMode(2, INPUT);                  /* TDC pulses from the chip        */
                                        /* (the chip drives the line     */
                                        /*  actively: no pull-up needed) */
    /* INT0: call on_tdc() at every LOW -> HIGH edge of pin 2. The chip's
       TDC pulse is only 50 us long -- far too short to be caught reliably
       by polling the pin in loop(); the edge interrupt never misses it.  */
    attachInterrupt(digitalPinToInterrupt(2), on_tdc, RISING);
    /* F("..."): the string stays in flash memory (32 KB) and is read from
       there; without F() every string literal is copied into the 2 KB
       RAM at start-up. Lines starting with '#' are comments for the CSV
       reader.                                                            */
    Serial.println(F("# Sheet 4.2: Timer1 sampling of the knock signal"));
}

/* ---------------- loop(): one block per call -------------------------- */
/* Purpose: record one block of NBUF samples, print it as CSV and print
   the summary statistics; called again and again by the Arduino core.
   Outputs (Serial): CSV "n,adc,tdc", then "# pot: ..." and
   "# quiet window ..." summary lines.
   DSP idea: block processing -- acquisition (real time, interrupt
   driven) and evaluation/output (not real time) are separated in time.
   The blocks are therefore NOT contiguous: between two blocks the
   engine keeps turning while the Uno prints.                            */
void loop()
{
    uint16_t i, k;
    /* loop counters: i = sample index (printing, quiet window),
       k = index of a TDC-flagged sample. 16 bit because NBUF > 255.     */

    /* ---- record one block (the CPU only waits here) ---- */
    /* All three mailbox variables are reset BEFORE the timer starts, so
       the ISR cannot interfere with these writes (see "Atomicity").     */
    nbuf = 0; done = false; tdc_seen = 0;   /* empty buffer, no old flag  */
                                        /* (tdc_seen = 0: a TDC that came */
                                        /*  while printing must not mark */
                                        /*  the first new sample)        */
    timer1_start();                         /* the ISR now fills buf[]    */
    uint32_t guard = 0;                 /* safety: timer not running?     */
                                        /* (32 bit: counts to 3 million) */
    /* busy wait until the ISR reports "done"; the guard ends the wait
       after a while if (a) is not done yet (timer never fires)         */
    /* The block itself takes NBUF / FS_HZ = 80 ms; 3 million loop passes
       take clearly longer (a few seconds), so the guard only trips if
       the timer is not running at all.                                  */
    while (!done && ++guard < 3000000UL) { }
    /* timeout: print a hint, wait 1 s (not to flood the monitor) and
       leave loop() early; the Arduino core calls it again              */
    if (!done) { Serial.println(F("# timeout: Timer1 not running")); delay(1000); return; }

    /* ---- slow signal: potentiometer, read while the timer is stopped ---- */
    /* (the Uno has one ADC: a reading here cannot collide with the ISR) */
    /* analogRead() switches the multiplexer to A0, converts (~104 us)
       and returns the 10-bit code 0..1023. int is enough (16 bit).      */
    int pot = analogRead(A0);

    /* ---- print the block ---- */
    /* CSV: sample index, 10-bit ADC code (bits 0..9), TDC flag (bit 15) */
    /* Header line first: a CSV reader (spreadsheet, Python) uses it to
       name the columns. Printing 400 lines of ~10 characters takes
       ~0.35 s at 115200 baud -- much longer than the recording itself.  */
    Serial.println(F("n,adc,tdc"));
    for (i = 0; i < NBUF; i++) {
        Serial.print(i); Serial.print(',');
        /* 0x03FF = binary 11 1111 1111: keeps bits 0..9 (the ADC code),
           removes the TDC flag in bit 15                                */
        Serial.print(buf[i] & 0x03FF); Serial.print(',');  /* mask flag   */
        /* shift right by 15: only bit 15 remains, as 0 or 1             */
        Serial.println(buf[i] >> 15);                      /* flag only   */
    }

    /* ---- (c) noise in the quiet window after every TDC ---- */
    /* The engine turns 6 * rpm degrees per second, so one degree lasts
       1 / (6 rpm) s and contains FS / (6 rpm) samples.                   */
    /* Idea: in a crank-angle window where neither combustion vibration
       nor knock is present, the signal is offset + sensor noise only.
       Its standard deviation over many windows estimates the noise that
       the ADC sees (in LSB). The window position in samples follows from
       the nominal speed RPM_NOM: angle (deg) * spd = samples after TDC. */
    /* float: the Uno has no FPU, but these few operations per block cost
       only microseconds; floating point is avoided only in the ISR.     */
    float spd = FS_HZ / (6.0 * RPM_NOM);          /* samples per degree */
    /* rounded INWARDS: every used sample lies inside 140..175 deg
       (at 3000 rpm: spd = 0.278 -> samples 39..48)                      */
    /* ceil/floor return a floating-point value; the cast (uint16_t)
       converts it to the integer index                                  */
    uint16_t i0 = (uint16_t)ceil(QW_DEG0 * spd), i1 = (uint16_t)floor(QW_DEG1 * spd);
    /* mean and standard deviation over all quiet windows of the block:
       s1 = sum v, s2 = sum v^2, cnt = number of samples                  */
    /* One pass over the data with running sums (no second buffer needed).
       Types: s1 is long (32 bit) because up to 400 codes of up to 1023
       (409200) do not fit into the 16-bit int of the AVR. s2 is float:
       it holds ~7 significant digits, enough for the noise levels here
       (see the remark at the std formula below).                         */
    long s1 = 0; float s2 = 0; uint16_t cnt = 0;
    for (k = 0; k < NBUF; k++) {
        /* only samples carrying the TDC mark start a window             */
        if (!(buf[k] & 0x8000)) continue;          /* TDC at sample k     */
        /* window = samples k+i0 .. k+i1; "i < NBUF" stops at the end of
           the buffer (the window of a late TDC may be cut off)          */
        for (i = k + i0; i <= k + i1 && i < NBUF; i++) {  /* window       */
            int v = buf[i] & 0x03FF;               /* ADC code            */
            /* accumulate; (float)v * v: square in float, because v * v
               in int would overflow 16 bit for v > 181                  */
            s1 += v; s2 += (float)v * v; cnt++;
        }
    }
    /* code -> volts: 5 V / 1024 per LSB                                  */
    /* (5.0 and 1024.0 are floating-point constants: the division is
       done in floating point; pot * 5 / 1024 in int would truncate)     */
    /* Serial.print(x, 3): print a floating-point value with 3 decimals  */
    Serial.print(F("# pot: code ")); Serial.print(pot);
    Serial.print(F(" = ")); Serial.print(pot * 5.0 / 1024.0, 3); Serial.println(F(" V"));
    if (cnt > 1) {                                 /* std needs >= 2      */
                                                   /* (and no TDC in the  */
                                                   /*  block -> no line)  */
        float m = (float)s1 / cnt;                 /* mean in LSB         */
                                                   /* (cast: float, not   */
                                                   /*  integer division)  */
        /* sample std: sum (v - m)^2 = s2 - cnt m^2, divided by cnt - 1   */
        /* (cnt - 1: unbiased estimate, since m is estimated from the
           same data.) Numerical caveat: s2 and cnt m^2 are large, nearly
           equal numbers (~2e7 for codes near 512); their difference loses
           the leading digits of float. For noisy signals this costs well
           below 1 %, but a std far below 1 LSB is only roughly resolved.
           A two-pass computation (mean first, then sum (v - m)^2) would
           avoid this at the cost of a second loop.                       */
        float sd = sqrt((s2 - cnt * m * m) / (cnt - 1));
        /* summary line: window, number of samples, mean, std in LSB and
           in mV (1 LSB = 5000 mV / 1024 = 4.88 mV)                       */
        Serial.print(F("# quiet window samples ")); Serial.print(i0);
        Serial.print(F("..")); Serial.print(i1);
        Serial.print(F(" after TDC, n = ")); Serial.print(cnt);
        Serial.print(F(", mean = ")); Serial.print(m, 2);
        Serial.print(F(" LSB, std = ")); Serial.print(sd, 2);
        Serial.print(F(" LSB = ")); Serial.print(sd * 5000.0 / 1024.0, 1);  /* mV */
        Serial.println(F(" mV"));
    }
    /* pause between blocks: keeps the Serial Monitor readable. delay()
       uses Timer0 (millis), so it works although Timer1 is stopped.     */
    delay(200);                         /* pause between blocks           */
}
