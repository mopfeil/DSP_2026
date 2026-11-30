/*
 * Sheet 2, Exercise 2.2 -- closed lambda control loop
 * (student template, Arduino Uno + lambda-probe chip)
 *
 *   D9  -> lam:INJ   fuel command as PWM (analogWrite, 490 Hz),
 *                    duty 50 % = stoichiometric quantity q = 1
 *   A0  <- lam:O2    switching lambda sensor, 0.1 V lean ... 0.9 V rich
 *   A1  <- lam:LAM   true lambda / 2 (ground truth, not used by the controller)
 *
 * Two-point controller with integrator (+ optional P jump), period 10 ms.
 * CSV output every 10 ms: t_ms,u_o2,lambda,q,period_ms
 *
 * ---------------------------------------------------------------------
 * How the program is organised
 * ---------------------------------------------------------------------
 * The custom chip "lambda-probe" plays engine + exhaust + sensor: it reads
 * the fuel command q from the PWM duty cycle on INJ, adds the unmetered
 * air (slider "air"), delays everything by the transport delay (slider
 * "delay") and two first-order lags (wall film, sensor), and outputs the
 * switching sensor voltage on O2. This sketch is the ECU: it only sees
 * the 1-bit information "rich / lean" and must find q* = 1 + a by itself.
 *
 *   setup()  start serial output, PWM at q = 1, start the 10 ms clock
 *   loop()   wait for the next 10 ms tick -> read sensor -> controller
 *            (YOUR CODE) -> write PWM -> print one CSV line
 *
 * ---------------------------------------------------------------------
 * Your tasks (TODO map) -- all code goes into ONE place in loop(),
 * between "bool rich = ..." and "rich_old = rich;"
 * ---------------------------------------------------------------------
 *  (a) integrator:   q ramps down while rich, up while lean (slope RATE
 *                    per second), limited to 0.5 .. 1.5.  -> limit cycle
 *  (b) period:       measure the time between two lean -> rich switches
 *                    and store it in period_ms (printed in the last column).
 *  (c) no code:      move the "air" slider, watch the mean of q move to the
 *                    new q* (integral action).
 *  (d) P jump:       add PJUMP at every switch (towards the other side),
 *                    then experiment with PJUMP and RATE (constants below).
 *  For (b) and (d) change only the constants at the top / the slider
 *  "delay" of the chip -- the code structure stays the same.
 */

/* ---- tuning constants ----------------------------------------------------
   All parameters of the experiment live here, so that tasks (b)-(d) are
   changed in one spot. "const" instead of #define: typed, and visible in
   the debugger.                                                            */
const unsigned long TS_US = 10000;     /* controller period 10 ms           */
const float U_THR  = 0.45f;            /* rich/lean threshold in V          */
                                       /* (middle of 0.1 V lean / 0.9 V rich) */
const float RATE   = 0.2f;             /* integrator slope, q per second    */
                                       /* (task (d): try 0.1)               */
const float PJUMP  = 0.0f;             /* jump at each sensor switch        */
                                       /* (0 = pure I controller; (d): 0.03) */
const int   INJ_PIN = 9;               /* pin 9 = Timer1 PWM output OC1A    */

/* ---- controller state (global: must survive from one loop() to the next) */
unsigned long t_next,                  /* time of the next 10 ms tick in us */
              t_switch = 0;            /* millis() of the last lean->rich   */
                                       /* switch, 0 = none seen yet (b)     */
float q = 1.0f;                        /* fuel quantity, 1 = 50 % duty      */
                                       /* (start at the stoichiometric      */
                                       /*  guess, i.e. q* if a = 0)         */
bool  rich_old = false;                /* sensor state of the previous tick */
                                       /* -> switch detection for (b), (d)  */
unsigned int period_ms = 0;            /* last measured period (b), 0 = none */

/* ---- setup(): runs once after reset ---------------------------------------
   Opens the serial port, starts the PWM with q = 1 and prints the CSV
   header (so the Serial Monitor output can be pasted into a spreadsheet
   directly). t_next is initialised last, so the first tick comes right
   away and the period is not disturbed by the time setup() needed.      */
void setup()
{
    Serial.begin(115200);              /* 115200 baud = ~11.5 chars per ms  */
    pinMode(INJ_PIN, OUTPUT);          /* PWM pin as output                 */
    analogWrite(INJ_PIN, 128);         /* 128/255 = 50 % duty = q = 1       */
    Serial.println("t_ms,u_o2,lambda,q,period_ms");   /* CSV header line   */
    t_next = micros();                 /* reference time of the first tick  */
}

/* ---- loop(): one controller period per call --------------------------------
   Arduino calls loop() over and over. Every call waits for the next 10 ms
   tick, so the controller runs at a fixed sample rate -- the basis of
   every discrete-time controller (the integrator step RATE * Ts assumes
   a constant Ts!).                                                       */
void loop()
{
    /* Deadline loop: busy-wait until micros() reaches t_next. The cast to
       (long) of the DIFFERENCE makes the comparison correct even when
       micros() wraps around (every ~71 minutes); "micros() < t_next"
       would fail at the wrap.                                            */
    while ((long)(micros() - t_next) < 0) { }
    /* Next deadline = old deadline + Ts (not micros() + Ts): the tick
       times stay on an exact 10 ms grid, delays do not accumulate.       */
    t_next += TS_US;

    /* Read both analog inputs. Uno ADC: 10 bit (0..1023) over 0..5 V, so
       volts = counts * 5/1023. The sensor voltage u is what a real ECU
       sees; lam is ground truth from the chip (LAM pin = lambda/2, hence
       the factor 2) and is used ONLY for printing, never for control.    */
    float u   = analogRead(A0) * (5.0f / 1023.0f);       /* sensor voltage */
    float lam = 2.0f * analogRead(A1) * (5.0f / 1023.0f); /* ground truth   */

    /* ---- two-point controller with integrator ---------------------- */
    /* The whole information of the switching sensor: one bit.
       u > 0.45 V -> rich (lambda < 1, too much fuel)                     */
    bool rich = u > U_THR;
    /* TODO (a): integrator: decrease q with slope RATE (per second) while
       the mixture is rich, increase it while lean; the controller runs
       every TS_US microseconds. Limit q to 0.5 .. 1.5.
         Where:  here, one statement for the ramp + the limits.
         What:   q changes by RATE * Ts per tick, Ts in SECONDS
                 (TS_US * 1e-6f); the sign depends on "rich".
         Why:    q is the integral of a two-valued slope (+-RATE): it keeps
                 moving towards q* as long as the sensor reports the same
                 state -> the controller finds q* without knowing the air
                 leak. The limits keep the PWM duty in 25..75 % and stop
                 q from running away if the sensor is dead (anti-windup).
         Check:  q in the Serial Monitor is a triangle wave, u a square
                 wave; period about 4 * (Td + 20 ms + 30 ms).
       TODO (b): at every lean -> rich switch store the time since the
       previous one in period_ms (use millis()).
         Where:  here, before "rich_old = rich" (that line destroys the
                 information you need).
         What:   lean -> rich means  rich && !rich_old. Store
                 millis() - t_switch in period_ms (skip the very first
                 switch, when t_switch is still 0), then t_switch = millis().
         Why:    only switches of the SAME direction are one full period
                 apart; the period is the quantity measured in task (b).
       TODO (d): add the jump PJUMP at every switch of the sensor.
         Where:  here, also inside a "rich != rich_old" test.
         What:   lean -> rich: q -= PJUMP;  rich -> lean: q += PJUMP.
         Why:    the jump removes part of the overshoot r * Tl immediately
                 -> shorter period (4 Tl - 2 P/r) and smaller lambda
                 amplitude. With PJUMP = 0 (default) nothing changes, so
                 (a)-(c) work with the same code.                         */
    rich_old = rich;                   /* remember the state for the next tick */

    /* Output to the "injector": duty = q / 2, 8-bit PWM (0..255).
       127.5 * q maps q = 1 to 50 % duty, + 0.5 rounds to the nearest
       integer instead of truncating.                                     */
    analogWrite(INJ_PIN, (int)(127.5f * q + 0.5f));

    /* One CSV line per tick: ~30 characters = ~2.6 ms of UART time, fits
       into the 10 ms period (otherwise Serial.print would block and
       destroy the timing). Columns as in the header in setup().          */
    Serial.print(millis());   Serial.print(',');     /* time in ms         */
    Serial.print(u, 3);       Serial.print(',');     /* sensor voltage, V  */
    Serial.print(lam, 3);     Serial.print(',');     /* true lambda        */
    Serial.print(q, 4);       Serial.print(',');     /* fuel command       */
    Serial.println(period_ms);                       /* last period, ms (b) */
}
