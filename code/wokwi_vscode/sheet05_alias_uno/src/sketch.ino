/*
 * Sheet 5, Exercise 5.2 -- Aliasing made visible (Arduino Uno)
 * (student template -- complete the parts marked TODO)
 *
 * Timer1 samples the KNOCK output of the engine-sim chip (A0) into a RAM
 * block, together with the chip's ground truth: KNK (pin 3, HIGH during a
 * knock burst) and TDC (pin 2, INT0). After each block the sketch cuts out
 * every knock burst and every valve burst, averages their spectra
 * (burst_spectrum.h) over all blocks so far and prints the peaks next to
 * the alias frequencies predicted with the folding rule.
 *   pin 8 toggles at every sample -> D0 "D0_sample_clock_pin8"
 * The sampling period is a multiple of the chip's 20 us update period, so
 * every sample sees exactly one chip update (why: Ex. 5.2 d).
 *
 * TODO map -- recommended order (a), (b), (c), (d)
 *  (a) start_timer1_sampling_clock(): OCR1A for SAMPLING_PERIOD_US.
 *      Without (a) the ISR fires back to back (fs is not the printed one).
 *  (b) ISR: KNK flag (bit 14) and TDC flag (bit 15).
 *      Without (b) no bursts are found.
 *  (c) alias_frequency_hz(): the folding rule (prediction table in setup).
 *  (d) analyse_recorded_block(): first sample of a valve burst.
 */
#include "burst_spectrum.h"

/* 10 -> 200 us = 5 kHz;  8 -> 6.25 kHz;  6 -> 120 us = 8.33 kHz (close to
   the limit: one analogRead takes ~112 us)                             */
#define CHIP_UPDATES_PER_SAMPLE 10
#define SAMPLING_PERIOD_US      (20UL * CHIP_UPDATES_PER_SAMPLE)
#define SAMPLING_RATE_HZ        (1000000.0 / SAMPLING_PERIOD_US)
#define SAMPLES_PER_BLOCK       512     /* 1 KB of the 2 KB RAM            */
#define NUMBER_OF_FREQUENCIES   51      /* grid 0..fs/2: 2 x 204 bytes     */
/* segment lengths: knock 4 tau = 3.2 ms, valve 5 tau = 2 ms (rounded up
   to whole samples in integer arithmetic)                              */
#define KNOCK_SEGMENT_SAMPLES   ((int)((3200 + SAMPLING_PERIOD_US - 1) / SAMPLING_PERIOD_US))
#define VALVE_SEGMENT_SAMPLES   ((int)((2000 + SAMPLING_PERIOD_US - 1) / SAMPLING_PERIOD_US))

/* Shared with the ISRs -> volatile */
volatile uint16_t recorded_samples[SAMPLES_PER_BLOCK];  /* format: burst_spectrum.h */
volatile uint16_t number_of_samples_recorded = 0;
volatile bool block_complete = false;
volatile uint8_t tdc_pulse_since_last_sample = 0;

/* Spectra and counters accumulate over all blocks (running average) */
float knock_power_spectrum[NUMBER_OF_FREQUENCIES];
float valve_power_spectrum[NUMBER_OF_FREQUENCIES];
long total_knock_bursts = 0;
long total_valve_bursts = 0;
uint16_t blocks_analysed = 0;
bool knock_burst_shown = false;

/* INT0 handler: the next sample carries the TDC mark */
void remember_tdc_pulse()
{
    tdc_pulse_since_last_sample = 1;
}

/* Timer1 compare match: one sample + two flag bits per period */
ISR(TIMER1_COMPA_vect)
{
    PINB = _BV(PB0);                    /* toggle pin 8: sample marker */
    uint16_t sample = analogRead(A0);   /* knock signal, 10-bit code */
    /* TODO (b): set KNK_FLAG_BIT if KNK (pin 3 = PIND bit PD3) is HIGH; set
       TDC_FLAG_BIT if tdc_pulse_since_last_sample, and clear that flag.  */
    /* store, advance, and stop when the block is full */
    recorded_samples[number_of_samples_recorded] = sample;
    number_of_samples_recorded++;
    if (number_of_samples_recorded >= SAMPLES_PER_BLOCK) {
        TIMSK1 = 0;                     /* block full: stop sampling */
        block_complete = true;
    }
}

/* CTC mode, prescaler 8: 2 timer ticks per microsecond. Timer0 (millis)
   is switched off during the block: its ISR could delay ours (jitter). */
void start_timer1_sampling_clock()
{
    noInterrupts();
    TCCR1A = 0;                         /* no PWM */
    TCCR1B = _BV(WGM12) | _BV(CS11);    /* CTC, clk/8 = 2 MHz, starts the timer */
    /* TODO (a): compare value for SAMPLING_PERIOD_US; one period lasts
       (OCR1A + 1) ticks of 0.5 us. Check: 5 kHz -> 399.              */
    OCR1A  = 0;                         /* placeholder */
    TCNT1  = 0;
    TIFR1  = _BV(OCF1A);                /* clear a stale compare flag */
    TIMSK1 = _BV(OCIE1A);               /* our interrupt on */
    TIMSK0 = 0;                         /* millis() interrupt off */
    interrupts();
}

void stop_timer1_sampling_clock()
{
    TIMSK1 = 0;                         /* no more samples */
    TIMSK0 = _BV(TOIE0);                /* millis() again */
}

/* (c) Folding rule: the apparent frequency in [0, fs/2]. */
float alias_frequency_hz(float tone_frequency_hz, float sampling_rate_hz)
{
    /* TODO (c): fold into [0, fs) with fmod(), then mirror the upper half
       into [0, fs/2] (f -> fs - f). Check: 6500 Hz at fs = 5000 Hz -> 1500 Hz. */
    (void)sampling_rate_hz;             /* silences "unused" */
    return tone_frequency_hz;           /* placeholder: no aliasing */
}

/* Knock burst = rising KNK edge; valve burst = 90 deg after each TDC.
   A segment must lie completely inside the block.                      */
void analyse_recorded_block()
{
    int sample_index;
    int previous_tdc_sample = -1;       /* -1 = no TDC seen yet in this block */
    int knock_bursts = 0;
    int valve_bursts = 0;
    for (sample_index = 1; sample_index < SAMPLES_PER_BLOCK; sample_index++) {
        /* --- knock burst: KNK flag goes from 0 to 1 --- */
        bool knk_rising_edge = (recorded_samples[sample_index] & KNK_FLAG_BIT) && !(recorded_samples[sample_index - 1] & KNK_FLAG_BIT);
        if (knk_rising_edge && sample_index + KNOCK_SEGMENT_SAMPLES <= SAMPLES_PER_BLOCK) {
            add_burst_power_spectrum(recorded_samples, sample_index, KNOCK_SEGMENT_SAMPLES, SAMPLING_RATE_HZ,
                                     knock_power_spectrum, NUMBER_OF_FREQUENCIES);
            knock_bursts++;
            /* once: show the first burst that fits with some margin */
            if (!knock_burst_shown && sample_index >= KNOCK_SEGMENT_SAMPLES / 4 &&
                sample_index + 2 * KNOCK_SEGMENT_SAMPLES <= SAMPLES_PER_BLOCK) {
                Serial.println(F("# first knock burst (ADC code, K = KNK pin HIGH):"));
                print_samples_as_bars(recorded_samples, sample_index - KNOCK_SEGMENT_SAMPLES / 4, 2 * KNOCK_SEGMENT_SAMPLES);
                knock_burst_shown = true;
            }
        }
        /* --- valve burst: measured from a TDC --- */
        if (!(recorded_samples[sample_index] & TDC_FLAG_BIT)) continue;   /* no TDC here */
        if (previous_tdc_sample >= 0) {     /* need two TDCs for the distance */
            /* TODO (d): the valve burst starts 90 deg after this TDC; two
               TDCs (sample_index, previous_tdc_sample) are 180 deg apart. */
            int first_valve_sample = sample_index;   /* placeholder */
            if (first_valve_sample + VALVE_SEGMENT_SAMPLES <= SAMPLES_PER_BLOCK) {
                add_burst_power_spectrum(recorded_samples, first_valve_sample, VALVE_SEGMENT_SAMPLES, SAMPLING_RATE_HZ,
                                         valve_power_spectrum, NUMBER_OF_FREQUENCIES);
                valve_bursts++;
            }
        }
        previous_tdc_sample = sample_index;
    }

    /* --- report: counts and the averaged spectrum peaks --- */
    total_knock_bursts += knock_bursts;
    total_valve_bursts += valve_bursts;
    blocks_analysed++;
    Serial.print(F("# block "));
    Serial.print(blocks_analysed);
    Serial.print(F(": "));
    Serial.print(knock_bursts);
    Serial.print(F(" knock, "));
    Serial.print(valve_bursts);
    Serial.print(F(" valve bursts; total "));
    Serial.print(total_knock_bursts);
    Serial.print(F(" / "));
    Serial.println(total_valve_bursts);
    Serial.print(F("#   knock bursts, averaged spectrum peaks:"));
    print_spectral_peaks(knock_power_spectrum, NUMBER_OF_FREQUENCIES, SAMPLING_RATE_HZ);
    Serial.print(F("#   valve bursts, averaged spectrum peaks:"));
    print_spectral_peaks(valve_power_spectrum, NUMBER_OF_FREQUENCIES, SAMPLING_RATE_HZ);
}

/* One line "tone -> alias" (F() strings stay in flash, RAM is scarce) */
void print_prediction(const __FlashStringHelper *component_name, float tone_frequency_hz)
{
    Serial.print(F("# predicted: "));
    Serial.print(component_name);
    Serial.print(' ');
    Serial.print(tone_frequency_hz, 0);
    Serial.print(F(" Hz -> "));
    Serial.print(alias_frequency_hz(tone_frequency_hz, SAMPLING_RATE_HZ), 0);
    Serial.println(F(" Hz"));
}

void setup()
{
    Serial.begin(115200);
    pinMode(8, OUTPUT);                 /* D0_sample_clock_pin8 */
    pinMode(3, INPUT);                  /* KNK of the chip */
    pinMode(2, INPUT);                  /* TDC of the chip (INT0) */
    attachInterrupt(digitalPinToInterrupt(2), remember_tdc_pulse, RISING);

    /* settings, then the predictions of the folding rule (c) */
    Serial.print(F("# Sheet 5.2 Uno: fs = "));
    Serial.print(SAMPLING_RATE_HZ, 1);
    Serial.print(F(" Hz, segments: knock "));
    Serial.print(KNOCK_SEGMENT_SAMPLES);
    Serial.print(F(", valve "));
    Serial.print(VALVE_SEGMENT_SAMPLES);
    Serial.print(F(" samples, spectrum grid "));
    Serial.print(SAMPLING_RATE_HZ / 2 / (NUMBER_OF_FREQUENCIES - 1), 1);
    Serial.println(F(" Hz"));
    print_prediction(F("knock mode 1"), 6500);
    print_prediction(F("valve impact"), 8000);
    print_prediction(F("knock mode 2"), 10500);
}

/* Record one block, then analyse it. Blocks are not contiguous: the
   engine keeps turning while the Uno computes and prints.              */
void loop()
{
    /* reset before the timer starts, so the ISR cannot interfere */
    number_of_samples_recorded = 0;
    block_complete = false;
    tdc_pulse_since_last_sample = 0;

    /* record: the ISR fills the block, loop() only waits */
    start_timer1_sampling_clock();
    uint32_t wait_loop_passes = 0;      /* trips only if the timer never runs */
    while (!block_complete && ++wait_loop_passes < 3000000UL) { }
    stop_timer1_sampling_clock();
    if (!block_complete) {
        Serial.println(F("# timeout: Timer1 not running"));
        delay(1000);
        return;
    }

    /* evaluate and print (takes longer than the recording) */
    analyse_recorded_block();
}
