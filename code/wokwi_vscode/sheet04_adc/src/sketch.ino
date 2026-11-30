/*
 * Sheet 4, Exercise 4.2 -- Timer-driven ADC sampling (Arduino Uno)
 * (student template -- complete the parts marked TODO)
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
 * ---------------------------------------------------------------------
 * Your tasks (TODO map) -- recommended order: (a), (b), (c)
 * ---------------------------------------------------------------------
 *  (a) timer1_start(): CTC mode, prescaler 8, compare value OCR1A for
 *      FS_HZ. Without (a) the timer never fires and loop() prints
 *      "# timeout: Timer1 not running".
 *  (b) ISR: debug pins, ADC reading, TDC flag. Then record the logic
 *      analyzer (D0 = sampling period, D1 = ISR duration, wokwi.vcd).
 *  (c) loop(): index range i0..i1 of the quiet window after a TDC.
 *  (d) no code: potentiometer, read the code several times.
 */
#define FS_HZ    5000UL       /* sampling rate, Hz                         */
#define NBUF     400          /* samples per block (800 bytes of 2 KB RAM)  */
                              /* = 80 ms = 4 revolutions at 3000 rpm        */
#define RPM_NOM  3000.0       /* engine speed set with the chip slider      */
                              /* (only used for the quiet-window position)  */
#define QW_DEG0  140.0        /* quiet window after TDC, degrees            */
#define QW_DEG1  175.0        /* (combustion over, next TDC not yet near)   */

/* Shared between the ISRs and loop() -> volatile: the compiler must not
   keep copies in registers, every access goes to RAM.                   */
volatile uint16_t buf[NBUF];  /* bit 15 = TDC flag, bits 0..9 = ADC code    */
                              /* (the flag in the free top bit of the 10-bit */
                              /*  code: no second array, RAM is scarce)     */
volatile uint16_t nbuf = 0;   /* number of samples recorded so far         */
volatile bool done = false;   /* set by the ISR when the block is full      */
volatile uint8_t tdc_seen = 0; /* set by on_tdc(), cleared by the sample ISR */

/* INT0 handler: only sets a flag (ISRs must be short). The next sample
   then carries the TDC mark -> TDC position with a resolution of one
   sample period (200 us = 3.6 deg at 3000 rpm).                         */
void on_tdc() { tdc_seen = 1; }

/* ---------------- Timer1 compare-match interrupt: one sample ---------- */
/* Called by the hardware each time TCNT1 reaches OCR1A (CTC mode resets
   TCNT1 to 0 at the same moment, so the next period starts by itself). */
ISR(TIMER1_COMPA_vect)
{
    /* TODO (b): set pin 9 HIGH (PORTB |= _BV(PB1)) and toggle pin 8
       (PINB = _BV(PB0)), read the knock signal on A1, set bit 15 if a TDC
       was seen since the last sample (and clear tdc_seen), store in buf[],
       set pin 9 LOW at the end of the ISR
         Why direct port access instead of digitalWrite(): ~0.1 us instead
         of ~4 us, so the debug pins do not distort what they measure.
         Pin 8 = PB0, pin 9 = PB1; writing a 1 into PINB toggles the pin.
         Order: pin 9 HIGH first, LOW as the very last statement, so the
         pulse on D1 covers the whole ISR (its width = ISR duration).
         v = analogRead(A1); then "if (tdc_seen) { v |= 0x8000; ... }".
         Check: D0 is a square wave, D1 shows one pulse per sample.     */
    uint16_t v = 0;                         /* placeholder: no reading    */
    buf[nbuf++] = v;                        /* store, advance the index   */
    if (nbuf >= NBUF) { TIMSK1 = 0; done = true; }   /* block complete     */
                                            /* TIMSK1 = 0: no more timer  */
                                            /* interrupts until restarted */
}

/* ---------------- (a) Timer1: CTC mode, prescaler 8 ------------------- */
/* CTC = "clear timer on compare match": TCNT1 counts 0, 1, ..., OCR1A,
   then restarts at 0 and raises the interrupt. One period therefore has
   OCR1A + 1 timer ticks. Timer1 is a 16-bit timer: OCR1A <= 65535.
   Note: Timer1 normally drives the PWM of pins 9/10 (analogWrite); here
   it belongs to the sampling, pin 9 is used as a plain digital output.  */
void timer1_start()
{
    noInterrupts();                     /* no interrupt during the setup  */
    TCCR1A = 0;                         /* no PWM outputs                  */
    /* TODO (a): CTC mode (bit WGM12) with prescaler 8 (bit CS11) in TCCR1B,
       compare value OCR1A for FS_HZ (timer clock F_CPU/8 = 2 MHz)
         TCCR1B: OR the two bits together with _BV(...).
         OCR1A: period = (OCR1A + 1) / 2 MHz  ->  solve for OCR1A. Write
         it with F_CPU and FS_HZ, not as a magic number, so changing FS_HZ
         keeps the sketch correct.
         Writing TCCR1B with a prescaler bit STARTS the timer.          */
    TCCR1B = 0;                         /* placeholder: timer stopped      */
    OCR1A  = 0;                         /* placeholder                     */
    TCNT1  = 0;                         /* start counting from 0           */
    TIFR1  = _BV(OCF1A);                /* clear a pending flag            */
                                        /* (writing 1 clears it -- AVR rule) */
    TIMSK1 = _BV(OCIE1A);               /* enable compare-match interrupt  */
    interrupts();                       /* from now on the ISR runs        */
}

/* ---------------- setup(): pins and TDC interrupt --------------------- */
void setup()
{
    Serial.begin(115200);
    pinMode(8, OUTPUT);                 /* debug pin: sampling instants    */
    pinMode(9, OUTPUT);                 /* debug pin: ISR busy             */
    pinMode(2, INPUT);                  /* TDC pulses from the chip        */
    attachInterrupt(digitalPinToInterrupt(2), on_tdc, RISING);
    Serial.println(F("# Sheet 4.2: Timer1 sampling of the knock signal"));
}

/* ---------------- loop(): one block per call -------------------------- */
void loop()
{
    uint16_t i, k;

    /* ---- record one block (the CPU only waits here) ---- */
    nbuf = 0; done = false; tdc_seen = 0;   /* empty buffer, no old flag  */
    timer1_start();                         /* the ISR now fills buf[]    */
    uint32_t guard = 0;                 /* safety: timer not running?     */
    /* busy wait until the ISR reports "done"; the guard ends the wait
       after a while if (a) is not done yet (timer never fires)         */
    while (!done && ++guard < 3000000UL) { }
    if (!done) { Serial.println(F("# timeout: Timer1 not running")); delay(1000); return; }

    /* ---- slow signal: potentiometer, read while the timer is stopped ---- */
    /* (the Uno has one ADC: a reading here cannot collide with the ISR) */
    int pot = analogRead(A0);

    /* ---- print the block ---- */
    /* CSV: sample index, 10-bit ADC code (bits 0..9), TDC flag (bit 15) */
    Serial.println(F("n,adc,tdc"));
    for (i = 0; i < NBUF; i++) {
        Serial.print(i); Serial.print(',');
        Serial.print(buf[i] & 0x03FF); Serial.print(',');  /* mask flag   */
        Serial.println(buf[i] >> 15);                      /* flag only   */
    }

    /* ---- (c) noise in the quiet window after every TDC ---- */
    /* The engine turns 6 * rpm degrees per second, so one degree lasts
       1 / (6 rpm) s and contains FS / (6 rpm) samples.                   */
    float spd = FS_HZ / (6.0 * RPM_NOM);          /* samples per degree */
    /* TODO (c): first/last sample index of the quiet window after a TDC
         i0 = QW_DEG0 * spd, i1 = QW_DEG1 * spd, as integers. Round
         INWARDS (ceil for i0, floor for i1), so that every used sample
         lies inside 140..175 deg -- a sample just outside could already
         contain combustion vibration.
         Check: at 3000 rpm about 10 samples per window.                */
    uint16_t i0 = 0, i1 = 0;                     /* placeholder: 1 sample */
    (void)spd;                                   /* silences "unused"     */
    /* mean and standard deviation over all quiet windows of the block:
       s1 = sum v, s2 = sum v^2, cnt = number of samples                  */
    long s1 = 0; float s2 = 0; uint16_t cnt = 0;
    for (k = 0; k < NBUF; k++) {
        if (!(buf[k] & 0x8000)) continue;          /* TDC at sample k     */
        for (i = k + i0; i <= k + i1 && i < NBUF; i++) {  /* window       */
            int v = buf[i] & 0x03FF;               /* ADC code            */
            s1 += v; s2 += (float)v * v; cnt++;
        }
    }
    /* code -> volts: 5 V / 1024 per LSB                                  */
    Serial.print(F("# pot: code ")); Serial.print(pot);
    Serial.print(F(" = ")); Serial.print(pot * 5.0 / 1024.0, 3); Serial.println(F(" V"));
    if (cnt > 1) {                                 /* std needs >= 2      */
        float m = (float)s1 / cnt;                 /* mean in LSB         */
        /* sample std: sum (v - m)^2 = s2 - cnt m^2, divided by cnt - 1   */
        float sd = sqrt((s2 - cnt * m * m) / (cnt - 1));
        Serial.print(F("# quiet window samples ")); Serial.print(i0);
        Serial.print(F("..")); Serial.print(i1);
        Serial.print(F(" after TDC, n = ")); Serial.print(cnt);
        Serial.print(F(", mean = ")); Serial.print(m, 2);
        Serial.print(F(" LSB, std = ")); Serial.print(sd, 2);
        Serial.print(F(" LSB = ")); Serial.print(sd * 5000.0 / 1024.0, 1);  /* mV */
        Serial.println(F(" mV"));
    }
    delay(200);                         /* pause between blocks           */
}
