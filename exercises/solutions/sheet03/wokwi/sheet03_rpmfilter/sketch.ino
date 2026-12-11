/*
 * Sheet 3, Exercise 3.3 -- smoothing the RPM estimate
 * (REFERENCE SOLUTION, Arduino Uno + engine-sim chip)
 *
 *   eng:CRANK -> D2 (INT0)
 *
 * The ISR time-stamps every rising crank edge with Timer1 (0.5 us) and
 * pushes tooth period + gap flag into a FIFO. loop() turns them into one
 * speed sample per tooth, smooths it with a moving average (running integer
 * sum) and an EMA, prints one CSV line per revolution and, after a speed
 * jump > TRIGGER_JUMP_RPM, a capture block plus its step-response evaluation.
 *
 * Solution map -- part (b), same steps as in sheet03_rpmoffline (a):
 *  1. loop():                       rpm = 2e6 / ticks, gap: x3 (mode >= 1),
 *                                   fed in 3 times (mode 2), chosen with #if
 *  2. filter_and_capture_sample():  integer running sum + ring buffer, EMA
 *  3. step_metrics():               normalised step response, k50, k90, D
 *  (c) no code: change GAP_MODE to 0 and 1, rebuild, compare.
 *  Experiment: start at 3000 rpm, then CLICK the rpm slider at 5000.
 */
#define MOVING_AVERAGE_LENGTH       16
#define GAP_MODE                    2   /* 0 naive, 1 one sample, 2 three samples */
#define TRIGGER_JUMP_RPM            150.0f
#define CAPTURE_LENGTH_SAMPLES      128
#define CAPTURE_PRETRIGGER_SAMPLES  32

const float EMA_ALPHA = 2.0f / (MOVING_AVERAGE_LENGTH + 1); /* same lag as the MA (Ex. 3.1 c) */
const byte CRANK_PIN = 2;

/* ISR -> loop FIFO. One writer, one reader, each index written by one side
   only and 8-bit accesses are atomic on the AVR: no locking needed. */
#define FIFO_LENGTH 32              /* power of two: wrap with & instead of % */
volatile uint16_t fifo_tooth_period_ticks[FIFO_LENGTH];
volatile uint8_t  fifo_is_gap[FIFO_LENGTH];
volatile uint8_t  fifo_write_index = 0;
uint8_t fifo_read_index = 0;
volatile uint16_t last_edge_timestamp_ticks, previous_tooth_period_ticks = 0;
volatile bool first_edge_seen = false;

/* Kept short: no float, no printing in the ISR. */
void on_rising_crank_edge(void)
{
    uint16_t edge_timestamp_ticks = TCNT1;
    /* unsigned 16-bit difference stays correct across the timer wrap (32.8 ms) */
    uint16_t tooth_period_ticks = edge_timestamp_ticks - last_edge_timestamp_ticks;
    last_edge_timestamp_ticks = edge_timestamp_ticks;
    if (!first_edge_seen) { first_edge_seen = true; return; }
    bool is_gap = (previous_tooth_period_ticks != 0) &&
                  (tooth_period_ticks > 2 * previous_tooth_period_ticks);   /* gap ~ 3 T */
    previous_tooth_period_ticks = tooth_period_ticks;
    fifo_tooth_period_ticks[fifo_write_index] = tooth_period_ticks;
    fifo_is_gap[fifo_write_index] = is_gap;
    fifo_write_index = (fifo_write_index + 1) & (FIFO_LENGTH - 1);
}

/* Integer running sum: exact (no float drift) and fast on the FPU-less Uno;
   int32 because 16 x 8000 rpm overflows int16. */
int16_t moving_average_ring_buffer_rpm[MOVING_AVERAGE_LENGTH];
uint8_t moving_average_oldest_index = 0;
int32_t moving_average_running_sum = 0;
float   ema_state_rpm = 0.0f;
bool    filters_preloaded = false;

/* Capture ring buffer with pre-trigger, like an oscilloscope. int16 and
   1-bit gap flags because the Uno has only 2 KB of RAM. */
int16_t capture_raw_rpm[CAPTURE_LENGTH_SAMPLES],
        capture_moving_average_rpm[CAPTURE_LENGTH_SAMPLES],
        capture_ema_rpm[CAPTURE_LENGTH_SAMPLES];
uint8_t capture_gap_bits[CAPTURE_LENGTH_SAMPLES / 8];
uint8_t capture_write_index = 0;                 /* = oldest record */
int16_t samples_left_after_trigger = -1;         /* -1: no trigger pending */
uint16_t trigger_holdoff_samples = 0;
bool    capture_complete = false;

float latest_moving_average_rpm;
float previous_non_gap_speed_rpm = 0.0f;

/* One speed sample -> both filters -> capture buffer. */
void filter_and_capture_sample(float tooth_speed_rpm, bool is_gap)
{
    int16_t tooth_speed_rpm_rounded = (int16_t)(tooth_speed_rpm + 0.5f);
    if (!filters_preloaded) {      /* avoids a start-up transient from 0 rpm */
        for (uint8_t i = 0; i < MOVING_AVERAGE_LENGTH; i++)
            moving_average_ring_buffer_rpm[i] = tooth_speed_rpm_rounded;
        moving_average_running_sum = (int32_t)tooth_speed_rpm_rounded * MOVING_AVERAGE_LENGTH;
        ema_state_rpm = tooth_speed_rpm;
        filters_preloaded = true;
    }
    /* moving average: add the newest value, subtract the oldest one */
    moving_average_running_sum +=
        tooth_speed_rpm_rounded - moving_average_ring_buffer_rpm[moving_average_oldest_index];
    moving_average_ring_buffer_rpm[moving_average_oldest_index] = tooth_speed_rpm_rounded;
    if (++moving_average_oldest_index >= MOVING_AVERAGE_LENGTH) moving_average_oldest_index = 0;
    /* cast first: an integer division would truncate */
    float moving_average_rpm = (float)moving_average_running_sum / MOVING_AVERAGE_LENGTH;
    ema_state_rpm += EMA_ALPHA * (tooth_speed_rpm - ema_state_rpm);

    latest_moving_average_rpm = moving_average_rpm;

    if (!capture_complete) {                         /* frozen while printing */
        capture_raw_rpm[capture_write_index]            = tooth_speed_rpm_rounded;
        capture_moving_average_rpm[capture_write_index] = (int16_t)(moving_average_rpm + 0.5f);
        capture_ema_rpm[capture_write_index]            = (int16_t)(ema_state_rpm + 0.5f);
        if (is_gap) capture_gap_bits[capture_write_index >> 3] |= (1 << (capture_write_index & 7));
        else        capture_gap_bits[capture_write_index >> 3] &= ~(1 << (capture_write_index & 7));
        capture_write_index = (capture_write_index + 1) % CAPTURE_LENGTH_SAMPLES;
        if (trigger_holdoff_samples) trigger_holdoff_samples--;
        if (!is_gap) {             /* in GAP_MODE 0 the gap would trigger every rev */
            if (samples_left_after_trigger < 0 && trigger_holdoff_samples == 0 &&
                previous_non_gap_speed_rpm > 0.0f &&
                fabs(tooth_speed_rpm - previous_non_gap_speed_rpm) > TRIGGER_JUMP_RPM)
                samples_left_after_trigger = CAPTURE_LENGTH_SAMPLES - CAPTURE_PRETRIGGER_SAMPLES;
            previous_non_gap_speed_rpm = tooth_speed_rpm;
        }
        if (samples_left_after_trigger > 0 && --samples_left_after_trigger == 0) {
            capture_complete = true;
            samples_left_after_trigger = -1;
        }
    }
}

/* Normalised step response of one filter's capture (oldest record = 0,
   trigger at CAPTURE_PRETRIGGER_SAMPLES):
     s[k] = (y[pretrigger + k] - baseline) / (final - baseline)
   Normalising makes any slider step comparable with the unit step of Ex. 3.1. */
#define FINAL_VALUE_SAMPLES 36
void step_metrics(const __FlashStringHelper *filter_name, const int16_t *capture_of_one_filter)
{
    float baseline_rpm = 0.0f, final_value_rpm = 0.0f, ramp_lag_D = 0.0f;
    /* -1: level not reached */
    int16_t first_k_at_50_percent = -1, first_k_at_90_percent = -1, record_index;
    for (record_index = 0; record_index < CAPTURE_PRETRIGGER_SAMPLES; record_index++)
        baseline_rpm +=
            capture_of_one_filter[(capture_write_index + record_index) % CAPTURE_LENGTH_SAMPLES];
    baseline_rpm /= CAPTURE_PRETRIGGER_SAMPLES;
    for (record_index = CAPTURE_LENGTH_SAMPLES - FINAL_VALUE_SAMPLES;
         record_index < CAPTURE_LENGTH_SAMPLES; record_index++)
        final_value_rpm +=
            capture_of_one_filter[(capture_write_index + record_index) % CAPTURE_LENGTH_SAMPLES];
    final_value_rpm /= FINAL_VALUE_SAMPLES;
    for (record_index = CAPTURE_PRETRIGGER_SAMPLES; record_index < CAPTURE_LENGTH_SAMPLES;
         record_index++) {
        float normalised_step_response =
            (capture_of_one_filter[(capture_write_index + record_index) % CAPTURE_LENGTH_SAMPLES]
             - baseline_rpm) / (final_value_rpm - baseline_rpm);
        if (first_k_at_50_percent < 0 && normalised_step_response >= 0.5f)
            first_k_at_50_percent = record_index - CAPTURE_PRETRIGGER_SAMPLES;
        if (first_k_at_90_percent < 0 && normalised_step_response >= 0.9f)
            first_k_at_90_percent = record_index - CAPTURE_PRETRIGGER_SAMPLES;
        ramp_lag_D += 1.0f - normalised_step_response;
    }
    Serial.print(F("# "));        Serial.print(filter_name);
    Serial.print(F(": base "));   Serial.print(baseline_rpm, 1);
    Serial.print(F(", final "));  Serial.print(final_value_rpm, 1);
    Serial.print(F(", 50% at k = ")); Serial.print(first_k_at_50_percent);
    Serial.print(F(", 90% at k = ")); Serial.print(first_k_at_90_percent);
    Serial.print(F(", D = sum(1-s) = ")); Serial.print(ramp_lag_D, 2);
    Serial.println(F(" samples"));
}

void setup()
{
    Serial.begin(115200);
    pinMode(CRANK_PIN, INPUT);
    /* Timer1 free running, prescaler 8: 16 MHz / 8 -> one tick = 0.5 us */
    TCCR1A = 0;
    TCCR1B = _BV(CS11);
    TIMSK1 = 0;
    attachInterrupt(digitalPinToInterrupt(CRANK_PIN), on_rising_crank_edge, RISING);
    Serial.println("rev,t_ms,rpm_raw,rpm_ma,rpm_ema");
    trigger_holdoff_samples = 2 * CAPTURE_LENGTH_SAMPLES;   /* let buffer and filters settle */
}

void loop()
{
    static uint32_t revolution_count = 0;
    static bool synced_on_gap = false;

    while (fifo_read_index != fifo_write_index) {
        uint16_t tooth_period_ticks = fifo_tooth_period_ticks[fifo_read_index];
        bool is_gap = fifo_is_gap[fifo_read_index];
        fifo_read_index = (fifo_read_index + 1) & (FIFO_LENGTH - 1);
        if (is_gap) synced_on_gap = true;
        if (!synced_on_gap) continue;

        /* one tooth = 1/60 rev -> rpm = 1 / T[s] = 2e6 / T[ticks of 0.5 us] */
        float tooth_speed_rpm = 2.0e6f / tooth_period_ticks;
        uint8_t times_into_filters = 1;
#if GAP_MODE >= 1
        if (is_gap) tooth_speed_rpm *= 3.0f;         /* gap spans 18 deg = 3 teeth */
#endif
#if GAP_MODE == 2
        if (is_gap) times_into_filters = 3;          /* one sample per 6 deg */
#endif
        for (uint8_t i = 0; i < times_into_filters; i++)
            filter_and_capture_sample(tooth_speed_rpm, is_gap);

        if (is_gap && !capture_complete) {           /* one CSV line per revolution */
            Serial.print(revolution_count++);               Serial.print(',');
            Serial.print(millis());                         Serial.print(',');
            Serial.print(previous_non_gap_speed_rpm, 1);    Serial.print(',');   /* raw, no gap */
            Serial.print(latest_moving_average_rpm, 1);     Serial.print(',');
            Serial.println(ema_state_rpm, 1);
        }
    }

    if (capture_complete) {
        Serial.println("# capture: k,raw,ma,ema,gap (k = 0: trigger)");
        for (int16_t record_index = 0; record_index < CAPTURE_LENGTH_SAMPLES; record_index++) {
            uint8_t ring_index = (capture_write_index + record_index) % CAPTURE_LENGTH_SAMPLES;
            Serial.print(record_index - CAPTURE_PRETRIGGER_SAMPLES);  Serial.print(',');
            Serial.print(capture_raw_rpm[ring_index]);                Serial.print(',');
            Serial.print(capture_moving_average_rpm[ring_index]);     Serial.print(',');
            Serial.print(capture_ema_rpm[ring_index]);                Serial.print(',');
            Serial.println((capture_gap_bits[ring_index >> 3] >> (ring_index & 7)) & 1);
        }
        Serial.println("# end of capture");
        step_metrics(F("MA "), capture_moving_average_rpm);
        step_metrics(F("EMA"), capture_ema_rpm);
        /* Printing took ~0.2 s, the FIFO has wrapped and holds garbage: clear
           it with interrupts off and resynchronise on the next gap. */
        noInterrupts();
        fifo_read_index = fifo_write_index;
        interrupts();
        synced_on_gap = false;
        trigger_holdoff_samples = 2 * CAPTURE_LENGTH_SAMPLES;
        capture_complete = false;
    }
}
