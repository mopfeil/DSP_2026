/*
 * Sheet 4, Exercise 4.2 -- Timer-driven ADC sampling (Arduino Uno)
 * (student template -- complete the parts marked TODO)
 *
 * Timer1 (CTC mode) fires an interrupt at SAMPLING_RATE_HZ; the ISR samples
 * the KNOCK output of the engine-sim chip (A1) into a RAM buffer. When the
 * block is full the timer stops and loop() prints it as CSV "n,adc,tdc",
 * followed by '#' summary lines (potentiometer A0, noise in the quiet
 * window 140..175 deg after each TDC).
 *   pin 8  toggles at every sample        -> logic analyzer D0
 *   pin 9  HIGH while the ISR is running  -> logic analyzer D1
 *   pin 2  (INT0) TDC pulses of the chip; the next sample is flagged
 * Record first, print afterwards: the UART (~11.5 kchar/s) cannot keep up
 * with 5000 CSV lines/s. A hardware timer, not a micros() loop, defines
 * the sampling instants -- no jitter from the loop code (Ex. 4.3).
 *
 * ATmega328P: 16 MHz, 2 KB RAM (hence the small buffer and F("...")
 * strings in flash), no FPU, int = 16 bit. ONE 10-bit SAR ADC behind a
 * multiplexer (A0..A5 share it), 125 kHz ADC clock, 13 clocks = 104 us per
 * conversion, 1 LSB = 5 V / 1024 = 4.88 mV. Timer0 runs millis()/delay(),
 * Timer1 (16 bit) is our sampling clock.
 * ISR rules: the main program is paused at any instruction; other
 * interrupts wait until the ISR returns -> keep ISRs short, never print.
 *
 * TODO map -- recommended order (a), (b), (c)
 *  (a) start_timer1_sampling_clock(): CTC mode, prescaler 8, OCR1A.
 *      Without (a) loop() prints "# timeout: Timer1 not running".
 *  (b) ISR: debug pins, ADC reading, TDC flag; then record the logic
 *      analyzer (D0 = sampling period, D1 = ISR duration, wokwi.vcd).
 *  (c) loop(): sample index range of the quiet window after a TDC.
 *  (d) no code: potentiometer, read the code several times.
 */

#define SAMPLING_RATE_HZ        5000UL  /* UL: 32-bit arithmetic on the AVR */
#define SAMPLES_PER_BLOCK       400     /* 800 bytes of 2 KB RAM            */
#define NOMINAL_ENGINE_RPM      3000.0  /* must match the chip's rpm slider */
#define QUIET_WINDOW_START_DEG  140.0
#define QUIET_WINDOW_END_DEG    175.0

/* Shared with the ISRs -> volatile (else "while (!block_complete)" may
   never see the change). loop() reads the 16-bit values only while the
   timer interrupt is off, so no atomicity problem on the 8-bit AVR. */
volatile uint16_t adc_samples_with_tdc_flag[SAMPLES_PER_BLOCK]; /* bit 15 = TDC */
volatile uint16_t number_of_samples_recorded = 0;
volatile bool block_complete = false;
volatile uint8_t tdc_pulse_since_last_sample = 0;

/* INT0 handler: only sets a flag; the next sample carries the TDC mark
   (resolution one sample period). The timer ISR stays the only ADC user. */
void remember_tdc_pulse()
{
    tdc_pulse_since_last_sample = 1;    /* picked up by the next timer ISR */
}

/* Timer1 compare match: one sample per period. The conversion starts a
   fixed time after the match -> constant delay, no jitter.
   Pin 8 = PB0, pin 9 = PB1; _BV(n) = (1 << n). The TDC mark uses the free
   bit 15 of the 10-bit code (no second array, RAM is scarce). */
ISR(TIMER1_COMPA_vect)
{
    /* TODO (b): pin 9 HIGH first (PORTB |= _BV(PB1)), toggle pin 8
       (PINB = _BV(PB0): writing 1 to PINx toggles), read A1, set bit 15
       if tdc_pulse_since_last_sample (and clear it); pin 9 LOW as the
       very last statement. Direct port access (~0.1 us) instead of
       digitalWrite (~4 us). Check: D0 square wave, one D1 pulse per sample. */
    uint16_t sample_with_tdc_flag = 0;  /* placeholder */

    /* store and advance the write index */
    adc_samples_with_tdc_flag[number_of_samples_recorded] = sample_with_tdc_flag;
    number_of_samples_recorded++;

    /* no bounds check in C: stop before writing past the buffer */
    if (number_of_samples_recorded >= SAMPLES_PER_BLOCK) {
        TIMSK1 = 0;                         /* compare interrupt off: no more samples */
        block_complete = true;              /* tells loop() to print */
    }
}

/* CTC mode: TCNT1 counts 0..OCR1A, then restarts and raises the interrupt,
   so one period = (OCR1A + 1) * prescaler / F_CPU; OCR1A <= 65535. The
   prescaler (1, 8, 64, 256, 1024) trades tick resolution for range.
   Registers are written with interrupts off: 16-bit writes take two byte
   accesses, and a half-configured timer must not fire. */
void start_timer1_sampling_clock()
{
    noInterrupts();
    TCCR1A = 0;                         /* clears the PWM bits the Arduino core set */
    /* TODO (a): TCCR1B = CTC (bit WGM12) + prescaler 8 (bit CS11), combined
       with _BV(...); writing a prescaler bit starts the timer.
       OCR1A from period = (OCR1A + 1) / 2 MHz, written with F_CPU and
       SAMPLING_RATE_HZ (no magic number). */
    TCCR1B = 0;                         /* placeholder: timer stopped */
    OCR1A  = 0;                         /* placeholder */
    TCNT1  = 0;
    TIFR1  = _BV(OCF1A);                /* writing 1 clears a stale flag (AVR rule) */
    TIMSK1 = _BV(OCIE1A);               /* enable the compare-match interrupt */
    interrupts();
}

void setup()
{
    Serial.begin(115200);
    pinMode(8, OUTPUT);                 /* logic analyzer D0: sample clock */
    pinMode(9, OUTPUT);                 /* logic analyzer D1: ISR duration */
    pinMode(2, INPUT);                  /* TDC pulses of the engine-sim chip */
    /* the 50 us TDC pulse is too short for polling -> edge interrupt */
    attachInterrupt(digitalPinToInterrupt(2), remember_tdc_pulse, RISING);
    Serial.println(F("# Sheet 4.2: Timer1 sampling of the knock signal"));
}

/* One block per call: record (interrupt driven), then print and evaluate.
   Blocks are not contiguous -- the engine keeps turning while we print. */
void loop()
{
    uint16_t sample_index, tdc_sample_index;

    /* --- 1. record one block ------------------------------------------ */
    /* reset before the timer starts, so the ISR cannot interfere */
    number_of_samples_recorded = 0;
    block_complete = false;
    tdc_pulse_since_last_sample = 0;
    start_timer1_sampling_clock();

    /* wait until the ISR reports a full buffer; the counter limit means
       seconds vs. 80 ms per block, so it trips only if the timer never runs */
    uint32_t wait_loop_passes = 0;
    while (!block_complete && ++wait_loop_passes < 3000000UL) { }
    if (!block_complete) {
        Serial.println(F("# timeout: Timer1 not running"));
        delay(1000);
        return;                         /* try again in the next loop() */
    }

    /* timer stopped -> the single ADC is free for the slow signal (d) */
    int potentiometer_code = analogRead(A0);

    /* --- 2. print the block as CSV ------------------------------------ */
    /* bits 0..9 = ADC code, bit 15 = TDC flag */
    Serial.println(F("n,adc,tdc"));
    for (sample_index = 0; sample_index < SAMPLES_PER_BLOCK; sample_index++) {
        Serial.print(sample_index);
        Serial.print(',');
        Serial.print(adc_samples_with_tdc_flag[sample_index] & 0x03FF);
        Serial.print(',');
        Serial.println(adc_samples_with_tdc_flag[sample_index] >> 15);
    }

    /* --- 3. noise in the quiet window --------------------------------- */
    /* (c) noise in the quiet window: there the signal is offset + sensor
       noise only. One degree lasts 1 / (6 rpm) s. Float is fine here
       (a few operations per block); it is avoided only in the ISR. */
    float samples_per_degree = SAMPLING_RATE_HZ / (6.0 * NOMINAL_ENGINE_RPM);
    /* TODO (c): window start/end in degrees * samples_per_degree, as integer
       indices, rounded INWARDS (ceil / floor) so that every used sample
       lies inside 140..175 deg. Check: at 3000 rpm about 10 samples per window. */
    uint16_t first_sample_in_quiet_window = 0;  /* placeholder */
    uint16_t last_sample_in_quiet_window = 0;   /* placeholder */
    (void)samples_per_degree;           /* silences "unused" */

    /* running sums; long because 400 * 1023 overflows the 16-bit int */
    long sum_of_codes = 0;
    float sum_of_squared_codes = 0;
    uint16_t number_of_quiet_samples = 0;

    /* every flagged sample is a TDC; add up the window samples after it */
    for (tdc_sample_index = 0; tdc_sample_index < SAMPLES_PER_BLOCK; tdc_sample_index++) {
        if (!(adc_samples_with_tdc_flag[tdc_sample_index] & 0x8000)) continue;   /* not a TDC */
        /* window samples; stop at the end of the buffer */
        for (sample_index = tdc_sample_index + first_sample_in_quiet_window;
             sample_index <= tdc_sample_index + last_sample_in_quiet_window && sample_index < SAMPLES_PER_BLOCK;
             sample_index++) {
            int adc_code = adc_samples_with_tdc_flag[sample_index] & 0x03FF;
            /* square in float: adc_code * adc_code overflows int above 181 */
            sum_of_codes += adc_code;
            sum_of_squared_codes += (float)adc_code * adc_code;
            number_of_quiet_samples++;
        }
    }

    /* --- 4. summary lines ('#' = ignored by the CSV reader) ------------- */
    /* (d) potentiometer: code and voltage, 1 LSB = 5 V / 1024 */
    Serial.print(F("# pot: code "));
    Serial.print(potentiometer_code);
    Serial.print(F(" = "));
    Serial.print(potentiometer_code * 5.0 / 1024.0, 3);
    Serial.println(F(" V"));

    /* mean and std of the quiet-window codes (std needs >= 2 samples) */
    if (number_of_quiet_samples > 1) {
        float mean_code_lsb = (float)sum_of_codes / number_of_quiet_samples;
        /* sample std (n - 1). One-pass variance subtracts two large, nearly
           equal floats (~2e7): fine for this noise, but a std far below
           1 LSB is only roughly resolved (two passes would avoid this). */
        float std_dev_lsb = sqrt((sum_of_squared_codes - number_of_quiet_samples * mean_code_lsb * mean_code_lsb) / (number_of_quiet_samples - 1));
        Serial.print(F("# quiet window samples "));
        Serial.print(first_sample_in_quiet_window);
        Serial.print(F(".."));
        Serial.print(last_sample_in_quiet_window);
        Serial.print(F(" after TDC, n = "));
        Serial.print(number_of_quiet_samples);
        Serial.print(F(", mean = "));
        Serial.print(mean_code_lsb, 2);
        Serial.print(F(" LSB, std = "));
        Serial.print(std_dev_lsb, 2);
        Serial.print(F(" LSB = "));
        Serial.print(std_dev_lsb * 5000.0 / 1024.0, 1);     /* LSB -> mV */
        Serial.println(F(" mV"));
    }
    delay(200);                         /* Timer0 (millis) still runs */
}
