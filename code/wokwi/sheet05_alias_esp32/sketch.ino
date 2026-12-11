/*
 * Sheet 5, Exercise 5.2 -- Aliasing made visible (ESP32)
 * (student template -- complete the parts marked TODO)
 *
 * Same measurement as on the Uno, but faster: a deadline loop with
 * micros() samples the KNOCK output of the engine-sim chip (GPIO 34, ADC1);
 * KNK (GPIO 27) and TDC (GPIO 26, interrupt) are stored with every sample.
 * After each block the knock and valve bursts are analysed
 * (burst_spectrum.h) and the averaged spectrum peaks are printed.
 *   GPIO 2 toggles at every sample -> D0 "D0_sample_clock_gpio2"
 * SAMPLING_PERIOD_US is a multiple of the chip update period 20 us:
 *   40 -> 25 kHz   (Nyquist 12.5 kHz > 10.5 kHz)
 *   60 -> 16.7 kHz (10.5 kHz aliases to 6.17 kHz!)
 *
 * TODO map
 *  (a) record_block(): wait for the deadline, count late samples, move
 *      the deadline. Without (a) the samples come as fast as the ADC can
 *      (fs is not the printed one).
 *  (c) alias_frequency_hz() and (d) the valve-burst start in
 *      analyse_recorded_block(): copy your Uno solution.
 */
#include "burst_spectrum.h"

#define SAMPLING_PERIOD_US      40UL
#define SAMPLING_RATE_HZ        (1000000.0 / SAMPLING_PERIOD_US)
#define SAMPLES_PER_BLOCK       2500    /* 100 ms at 25 kHz */
#define NUMBER_OF_FREQUENCIES   501
#define KNOCK_SEGMENT_SAMPLES   ((int)((3200 + SAMPLING_PERIOD_US - 1) / SAMPLING_PERIOD_US))
#define VALVE_SEGMENT_SAMPLES   ((int)((2000 + SAMPLING_PERIOD_US - 1) / SAMPLING_PERIOD_US))
#define KNOCK_PIN               34
#define KNK_PIN                 27
#define TDC_PIN                 26
#define SAMPLE_MARKER_PIN       2

static uint16_t recorded_samples[SAMPLES_PER_BLOCK];  /* format: burst_spectrum.h */
/* Spectra and counters accumulate over all blocks (running average) */
static float knock_power_spectrum[NUMBER_OF_FREQUENCIES];
static float valve_power_spectrum[NUMBER_OF_FREQUENCIES];
static long total_knock_bursts = 0;
static long total_valve_bursts = 0;
static int blocks_analysed = 0;
volatile uint8_t tdc_pulse_since_last_sample = 0;   /* set by the interrupt */

/* TDC interrupt: the next sample carries the TDC mark. IRAM_ATTR keeps
   the handler in internal RAM (required for ESP32 interrupt handlers). */
void IRAM_ATTR remember_tdc_pulse()
{
    tdc_pulse_since_last_sample = 1;
}

/* Deadline loop: the deadline moves by exactly one period per sample, so
   a late sample does not shift all later ones (no drift). Returns the
   number of samples taken more than half a period too late.            */
static uint32_t record_block()
{
    uint32_t late_samples = 0;
    uint32_t next_deadline_us = micros() + SAMPLING_PERIOD_US;
    int sample_index;
    int marker_level = 0;               /* current level of GPIO 2 */
    tdc_pulse_since_last_sample = 0;
    for (sample_index = 0; sample_index < SAMPLES_PER_BLOCK; sample_index++) {
        /* TODO (a): busy-wait until micros() reaches next_deadline_us; count
           the sample in late_samples if we are more than half a period
           behind; move the deadline by SAMPLING_PERIOD_US (never set it
           from micros(): that would accumulate drift). Compare times with
           the signed difference (int32_t)(micros() - next_deadline_us):
           correct also when micros() wraps around.                      */
        (void)next_deadline_us;

        /* toggle the marker pin: one edge per sample */
        marker_level ^= 1;
        digitalWrite(SAMPLE_MARKER_PIN, marker_level);

        /* knock signal (12-bit code) + ground truth flags of the chip */
        uint16_t sample = analogRead(KNOCK_PIN);
        if (digitalRead(KNK_PIN)) sample |= KNK_FLAG_BIT;
        if (tdc_pulse_since_last_sample) {
            sample |= TDC_FLAG_BIT;
            tdc_pulse_since_last_sample = 0;
        }
        recorded_samples[sample_index] = sample;
    }
    return late_samples;
}

/* (c) Folding rule: the apparent frequency in [0, fs/2]. */
static float alias_frequency_hz(float tone_frequency_hz, float sampling_rate_hz)
{
    /* TODO (c): fold into [0, fs) with fmod(), then mirror the upper half
       into [0, fs/2] (f -> fs - f). Check: 6500 Hz at fs = 5000 Hz -> 1500 Hz. */
    (void)sampling_rate_hz;             /* silences "unused" */
    return tone_frequency_hz;           /* placeholder: no aliasing */
}

/* Knock burst = rising KNK edge; valve burst = 90 deg after each TDC.
   A segment must lie completely inside the block.                      */
static void analyse_recorded_block()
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
    Serial.printf("# block %d: %d knock, %d valve bursts; total %ld / %ld\n",
                  blocks_analysed, knock_bursts, valve_bursts, total_knock_bursts, total_valve_bursts);
    Serial.print("#   knock bursts, averaged spectrum peaks:");
    print_spectral_peaks(knock_power_spectrum, NUMBER_OF_FREQUENCIES, SAMPLING_RATE_HZ);
    Serial.print("#   valve bursts, averaged spectrum peaks:");
    print_spectral_peaks(valve_power_spectrum, NUMBER_OF_FREQUENCIES, SAMPLING_RATE_HZ);
}

/* One line "tone -> alias" */
static void print_prediction(const char *component_name, float tone_frequency_hz)
{
    Serial.printf("# predicted: %s %.0f Hz -> %.0f Hz\n", component_name, tone_frequency_hz,
                  alias_frequency_hz(tone_frequency_hz, SAMPLING_RATE_HZ));
}

void setup()
{
    Serial.begin(115200);
    analogReadResolution(12);           /* codes 0..4095 */
    pinMode(KNK_PIN, INPUT);
    pinMode(TDC_PIN, INPUT);
    pinMode(SAMPLE_MARKER_PIN, OUTPUT);
    attachInterrupt(digitalPinToInterrupt(TDC_PIN), remember_tdc_pulse, RISING);

    /* settings, then the predictions of the folding rule (c) */
    Serial.printf("# Sheet 5.2 ESP32: fs = %.1f Hz, segments: knock %d, valve %d samples, spectrum grid %.1f Hz\n",
                  SAMPLING_RATE_HZ, KNOCK_SEGMENT_SAMPLES, VALVE_SEGMENT_SAMPLES,
                  SAMPLING_RATE_HZ / 2 / (NUMBER_OF_FREQUENCIES - 1));
    print_prediction("knock mode 1", 6500);
    print_prediction("valve impact", 8000);
    print_prediction("knock mode 2", 10500);
}

/* Record one block (no printing inside: it would break the deadlines),
   then analyse it. Must report 0 late samples, otherwise increase
   SAMPLING_PERIOD_US to the next multiple of 20.                       */
void loop()
{
    uint32_t late_samples = record_block();     /* record ... */
    Serial.printf("# late samples in this block: %lu\n", (unsigned long)late_samples);
    analyse_recorded_block();                   /* ... then evaluate */
}
