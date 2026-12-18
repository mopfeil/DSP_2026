"""Builds Butterworth_2nd_order_in_C.pptx: how to code the 2nd-order
Butterworth low-pass of Sheet 5, Exercise 5.3, step by step.

    python3 -I plots.py img      (plots, matplotlib)
    python3 -I gen.py            (deck, stdlib only)

Code excerpts are read from the reference solution, so the slides always
show the code the students get.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from pptxlite import Deck  # noqa: E402

SKETCH = os.path.join(HERE, "../../../code/solutions/wokwi/sheet05_antialias/sketch.ino")
IMG = os.path.join(HERE, "img")
OUT = os.path.join(HERE, "Butterworth_2nd_order_in_C.pptx")
STEPPER_URL = "https://claude.ai/artifact/FyDZPty2gyCnWTJj8e9wYK"  # Filter_Stepper.html

INK = "1B1F24"
DARK = "1B1F24"
RED = "D7263D"
STEEL = "4A6274"
MIST = "EEF1F3"
GREY = "6B7680"
AMBER = "FFB000"
WHITE = "FFFFFF"
MATH = "Cambria Math"


def function_source(signature_start):
    """Lines from the line that starts with signature_start up to the closing '}'."""
    lines = open(SKETCH).read().split("\n")
    for i, line in enumerate(lines):
        if line.startswith(signature_start):
            for j in range(i, len(lines)):
                if lines[j] == "}":
                    return "\n".join(lines[i:j + 1])
    raise SystemExit(f"not found in sketch: {signature_start}")


def m(text, **o):
    """math run"""
    r = {"text": text, "font": MATH}
    r.update(o)
    return r


def sub(text, **o):
    return m(text, sub=True, **o)


def sup(text, **o):
    return m(text, sup=True, **o)


deck = Deck("Coding a 2nd-order Butterworth low-pass in C")
TOTAL_STEPS = 6


def header(s, title, step=None, kicker=None):
    """Step badge (motif) + title at the same place on every content slide."""
    if step is not None:
        s.box(0.6, 0.48, 0.72, 0.72, fill=RED, geom="ellipse", name="Step badge",
              paras=[{"runs": [{"text": str(step), "bold": True}], "align": "c"}],
              size=24, color=WHITE, font=deck.head_font, inset=(0, 0, 0, 0))
        x = 1.55
    else:
        x = 0.6
    if kicker is None and step is not None:
        kicker = f"STEP {step} OF {TOTAL_STEPS}"
    if kicker:
        s.text(x, 0.36, 9, 0.3, {"runs": [{"text": kicker, "bold": True}]}, size=12,
               color=RED, name="Kicker")
    s.text(x, 0.62, 13.333 - x - 0.6, 0.75, title, size=34, bold=True, color=INK,
           font=deck.head_font, name="Title", anchor="t")


def card(s, x, y, w, h, title, paras, fill=MIST, title_color=INK, size=16, name="Card"):
    s.box(x, y, w, h, fill=fill, geom="roundRect", radius=6000, name=name,
          paras=[{"runs": [{"text": title, "bold": True}], "space_after": 6}] + paras,
          anchor="t", inset=(0.25, 0.2, 0.25, 0.15), size=size, color=title_color)


# ---------------------------------------------------------------- 1 title
s = deck.add_slide(bg=DARK)
s.text(0.8, 1.0, 6, 0.4, {"runs": [{"text": "SHEET 5  ·  EXERCISE 5.3", "bold": True}]},
       size=14, color=RED)
s.text(0.8, 1.55, 11.5, 2.2, ["Coding a 2nd-order Butterworth",
                              "low-pass in C"], size=48, bold=True, color=WHITE,
       font=deck.head_font, name="Title")
s.text(0.8, 3.75, 11, 1.0, "From the transfer function to 30 lines of C that simulate the "
       "analog anti-aliasing filter in front of the knock ADC, step by step",
       size=20, color="C9D1D9")
# motif preview: six step badges
for i in range(TOTAL_STEPS):
    s.box(0.8 + i * 0.95, 5.55, 0.6, 0.6, fill=RED if i == 0 else "2B3540", geom="ellipse",
          paras=[{"runs": [{"text": str(i + 1), "bold": True}], "align": "c"}],
          size=18, color=WHITE, inset=(0, 0, 0, 0), name=f"Badge {i + 1}")
s.text(0.8, 6.3, 8, 0.4, "six steps · code from the reference solution sketch.ino",
       size=14, color="9AA5AE")
s.notes_text(
    "Goal of this session: students understand every line of the given 2nd-order section "
    "simulator in sheet05_antialias and can extend it to 4th order themselves (task b).\n"
    "The code shown on the slides is read from the reference solution, so it matches what "
    "they open in Wokwi for VS Code.")

# ---------------------------------------------------------------- 2 context
s = deck.add_slide()
header(s, "What we are building", kicker="THE TASK")
y0 = 2.05
blocks = [("knock signal", "analog, x(t)", MIST, INK),
          ("AA low-pass, n = 2", "fc = 12 kHz", RED, WHITE),
          ("ADC", "fs = 25 or 50 kHz", MIST, INK),
          ("ESP32", "alias & noise table", MIST, INK)]
bw, gap = 2.45, 0.62
for i, (t1, t2, fill, col) in enumerate(blocks):
    x = 0.6 + i * (bw + gap)
    s.box(x, y0, bw, 1.15, fill=fill, geom="roundRect", radius=10000, shadow=(fill == RED),
          paras=[{"runs": [{"text": t1, "bold": True}], "align": "c"},
                 {"runs": [t2], "align": "c"}], size=17, color=col, name=f"Chain {t1}")
    if i:
        s.arrow(x - gap + 0.06, y0 + 0.575, x - 0.06, y0 + 0.575, color=INK, w=2.25)
s.text(0.6, 3.55, 5.9, 0.45, {"runs": [{"text": "The problem", "bold": True}]}, size=20, color=RED)
s.text(0.6, 4.05, 5.9, 2.8, [
    {"runs": ["The filter is ", {"text": "analog", "italic": True},
              ": it acts on x(t) before the ADC samples it."], "bullet": True, "space_after": 8},
    {"runs": ["A computer has no continuous time, so we simulate the analog world on a fine grid "
              "of 1 MHz (one step = 1 µs)."], "bullet": True, "space_after": 8},
    {"runs": ["The ADC then takes every 40th (25 kHz) or 20th (50 kHz) filter output."],
     "bullet": True}], size=17, color=INK)
s.text(6.95, 3.55, 5.8, 0.45, {"runs": [{"text": "What the code must do", "bold": True}]},
       size=20, color=RED)
s.code(6.95, 4.05, 5.8, 2.1,
       "/* every 1 us */\n"
       "y = filter_step(&filter, x);\n"
       "\n"
       "/* every 40th or 20th step */\n"
       "adc_sample = y;", size=15)
s.text(6.95, 6.3, 5.8, 0.6, "Everything else on these slides builds filter_step().",
       size=15, color=GREY, italic=True)
s.notes_text(
    "Sheet 5, 5.3: the program sheet05_antialias runs the 'analog world' on a 1 MHz grid. "
    "Four test signals (knock tones, a disturbance that aliases onto 6.5 kHz, white noise) "
    "go through filters of order 0, 1, 2, 4; both sampling rates are evaluated in one pass.\n"
    "Key idea to stress: we are not designing a digital filter for the microcontroller here; "
    "we simulate an analog circuit (e.g. a Sallen-Key stage) as precisely as possible.")

# ---------------------------------------------------------------- 3 roadmap
s = deck.add_slide()
header(s, "Six steps from formula to code", kicker="ROADMAP")
steps = [("Specify", "What does 'Butterworth, 2nd order' mean? |H|, ω₀, Q"),
         ("Differential equation", "Turn H(s) into y″ + (ω₀/Q) y′ + ω₀² y = ω₀² x"),
         ("State form", "Two 1st-order equations for (y, y′): the filter's memory"),
         ("Exact step", "Input held for 1 µs ⇒ new state = A · state + B · x"),
         ("C code", "struct, design function (once), step function (every µs)"),
         ("Verify", "Gain vs theory, step response, the classic bugs")]
for i, (t1, t2) in enumerate(steps):
    col, row = i % 3, i // 3
    x = 0.6 + col * 4.1
    y = 1.85 + row * 2.55
    s.box(x, y, 3.85, 2.25, fill=MIST, geom="roundRect", radius=6000, name=f"Step card {i + 1}")
    s.box(x + 0.25, y + 0.25, 0.6, 0.6, fill=RED, geom="ellipse",
          paras=[{"runs": [{"text": str(i + 1), "bold": True}], "align": "c"}],
          size=18, color=WHITE, inset=(0, 0, 0, 0), name=f"Step badge {i + 1}")
    s.text(x + 1.0, y + 0.3, 2.7, 0.5, {"runs": [{"text": t1, "bold": True}]}, size=19,
           color=INK, font=deck.head_font)
    s.text(x + 0.25, y + 1.05, 3.35, 1.1, t2, size=15, color=INK)
s.notes_text(
    "Steps 1-3 are paper, steps 4-5 are the code, step 6 is how students convince themselves "
    "it works. The same recipe works for any linear ODE: RC (task a), 2nd-order section, "
    "and through cascading for any Butterworth order (task b).")

# ---------------------------------------------------------------- 4 specify
s = deck.add_slide()
header(s, "Butterworth = maximally flat magnitude", step=1)
s.picture(os.path.join(IMG, "magnitude.png"), 0.45, 1.7, w=6.6,
          name="Magnitude plot", descr="Butterworth magnitude for orders 1, 2, 4 with fc = 12 kHz")
s.text(7.4, 1.8, 5.4, 0.4, {"runs": [{"text": "Magnitude of order n", "bold": True}]},
       size=18, color=RED)
s.text(7.4, 2.25, 5.4, 0.7, {"runs": [m("|H(f)|² = 1 / (1 + (f / f"), sub("c"), m(")"),
                                      sup("2n"), m(")")]}, size=22, color=INK)
s.text(7.4, 3.05, 5.4, 0.4, {"runs": [{"text": "Order n = 2 as a transfer function", "bold": True}]},
       size=18, color=RED)
s.text(7.4, 3.5, 5.4, 0.7, {"runs": [m("H(s) = ω"), sub("0"), sup("2"), m(" / (s² + (ω"),
                                     sub("0"), m("/Q) s + ω"), sub("0"), sup("2"), m(")")]},
       size=22, color=INK)
s.text(7.4, 4.35, 5.4, 2.6, [
    {"runs": [m("ω"), sub("0"), m(" = 2π f"), sub("c"), " = 2π · 12 kHz  (rad/s, not Hz!)"],
     "bullet": True, "space_after": 8},
    {"runs": [m("Q = 1/√2 ≈ 0.707"), " gives the flattest passband: −3.01 dB exactly at ",
              m("f"), sub("c")], "bullet": True, "space_after": 8},
    {"runs": ["Two poles on a circle of radius ", m("ω"), sub("0"), " at ±135°"],
     "bullet": True}], size=17, color=INK)
s.notes_text(
    "|H|^2 = 1/(1+(f/fc)^(2n)): all derivatives at f = 0 vanish up to order 2n-1, hence "
    "'maximally flat'. For n = 2 the denominator s^2 + sqrt(2) w0 s + w0^2 has poles "
    "w0 * exp(±j 135°), i.e. Q = 1/sqrt(2).\n"
    "Numbers for the knock band: -0.36 dB at 6.5 kHz, -2.00 dB at 10.5 kHz (the second knock "
    "mode already loses 20 %).")

# ---------------------------------------------------------------- 5 ODE
s = deck.add_slide()
header(s, "From H(s) to a differential equation", step=2)
s.text(0.6, 1.75, 6.0, 0.45, {"runs": [{"text": "Rule: s means d/dt", "bold": True}]},
       size=20, color=RED)
s.text(0.6, 2.25, 6.0, 1.6, [
    {"runs": [m("(s² + (ω"), sub("0"), m("/Q) s + ω"), sub("0"), sup("2"), m(") Y(s) = ω"),
              sub("0"), sup("2"), m(" X(s)")], "space_after": 10},
    {"runs": [m("⇓", color=RED)], "align": "l", "space_after": 10},
], size=22, color=INK)
s.box(0.6, 3.55, 6.0, 1.05, fill=MIST, geom="roundRect", radius=8000, name="ODE box",
      paras=[{"runs": [m("y″ + (ω"), sub("0"), m("/Q) y′ + ω"), sub("0"), sup("2"), m(" y = ω"),
                       sub("0"), sup("2"), m(" x")], "align": "c"}], size=26, color=INK)
s.text(0.6, 4.9, 6.0, 2.0, [
    {"runs": ["This is the equation an analog Sallen-Key stage obeys."], "bullet": True,
     "space_after": 8},
    {"runs": ["Simulating the filter = solving this ODE in time."], "bullet": True}],
       size=17, color=INK)
# mechanical analogy card
card(s, 7.1, 1.75, 5.65, 5.0, "Picture it as a mass on a spring", [
    {"runs": [m("y"), " position of the mass"], "bullet": True, "space_after": 6},
    {"runs": [m("x"), " where the spring is anchored (the input pulls)"], "bullet": True,
     "space_after": 6},
    {"runs": [m("ω"), sub("0"), sup("2"), m("(x − y)"), "  spring force"], "bullet": True,
     "space_after": 6},
    {"runs": [m("(ω"), sub("0"), m("/Q) y′"), "  damping"], "bullet": True, "space_after": 14},
    {"runs": ["Low Q: sluggish. High Q: rings. ", m("Q = 0.707"),
              ": as fast as possible with only 4.3 % overshoot."]},
], size=17, name="Analogy card")
s.notes_text(
    "Multiply H(s) out: Y(s)(s^2 + w0/Q s + w0^2) = w0^2 X(s); with zero initial conditions "
    "s^n corresponds to the n-th derivative.\n"
    "The mechanical picture helps later: the state of a mass is position AND velocity, "
    "which is exactly the state vector of step 3.")

# ---------------------------------------------------------------- 6 state form
s = deck.add_slide()
header(s, "Two first-order equations: the state", step=3)
s.text(0.6, 1.75, 6.0, 0.45, {"runs": [{"text": "Introduce v = y′ (the 'velocity')", "bold": True}]},
       size=20, color=RED)
s.box(0.6, 2.35, 6.0, 1.6, fill=MIST, geom="roundRect", radius=8000, name="State equations",
      paras=[{"runs": [m("p′ = v")], "space_after": 10},
             {"runs": [m("v′ = ω"), sub("0"), sup("2"), m(" (x − p) − (ω"), sub("0"), m("/Q) v")]}],
      size=24, color=INK, anchor="m", inset=(0.4, 0.1, 0.2, 0.1))
s.text(0.6, 4.25, 6.0, 2.6, [
    {"runs": [m("p"), " = position = filter output ", m("y")], "bullet": True, "space_after": 8},
    {"runs": [m("(p, v)"), " is everything the filter remembers between two steps"],
     "bullet": True, "space_after": 8},
    {"runs": ["Each filter instance needs its own state, so it goes into a struct"],
     "bullet": True}], size=17, color=INK)
s.text(7.1, 1.75, 5.65, 0.45, {"runs": [{"text": "In C", "bold": True}]}, size=20, color=RED)
s.code(7.1, 2.35, 5.65, 2.35,
       "struct BiquadSection {\n"
       "    float a11, a12, a21, a22; /* A */\n"
       "    float b1, b2;             /* B */\n"
       "    float position, velocity; /* state */\n"
       "};", size=15, highlight=(4,))
s.text(7.1, 4.95, 5.65, 1.8,
       "A and B are the step coefficients of the next slide. They are computed once; "
       "the state changes every microsecond.", size=16, color=GREY, italic=True)
s.notes_text(
    "Any n-th order ODE becomes n first-order ones. Here n = 2, state (y, y'). "
    "The names position/velocity in the code follow the mechanical picture.\n"
    "Point out: the struct is the whole filter. Four filters of the same type = four structs, "
    "the program uses filters[signal][order].")

# ---------------------------------------------------------------- 7 exact step idea
s = deck.add_slide()
header(s, "One step of 1 µs: a matrix multiply", step=4)
s.text(0.6, 1.75, 12.1, 0.9,
       "Assume the input x stays constant during the step (zero-order hold, as the grid "
       "gives it). Then the ODE is linear in the start state and in x, so the end state is",
       size=18, color=INK)
s.box(0.6, 2.8, 12.1, 1.3, fill=MIST, geom="roundRect", radius=8000, name="Step formula",
      paras=[{"runs": [m("( p, v )"), sub("new"), m("  =  "),
                       m("A", bold=True, color=RED), m(" · ( p, v )"), sub("old"), m("  +  "),
                       m("B", bold=True, color=RED), m(" · x")], "align": "c"}],
      size=30, color=INK)
card(s, 0.6, 4.4, 5.85, 2.4, "Why not just Euler?", [
    {"runs": [m("p += dt · v"), " etc. is only accurate for very small ",
              m("ω"), sub("0"), m(" dt"), "."], "space_after": 6},
    {"runs": ["Here ", m("ω"), sub("0"), m(" dt = 0.075"),
              ": Euler gives 5.1\u00a0% overshoot instead of 4.3\u00a0%."]}], size=16, name="Euler card")
card(s, 6.85, 4.4, 5.85, 2.4, "Same idea as the RC filter", [
    {"runs": ["Task (a) solves ", m("y′ = ω"), sub("c"), m("(x − y)"),
              " exactly over one step with x held constant."], "space_after": 6},
    {"runs": ["The 2nd-order section does the same with a 2×2 matrix."]}],
     size=16, name="RC card")
s.notes_text(
    "This is the exact discretisation of a linear ODE with zero-order-hold input: "
    "A = exp(M dt), B = M^-1 (exp(M dt) - I) b. We avoid the matrix exponential, see next slide.\n"
    "RC answer for task (a) (do not show on the slide): decay = exp(-2 pi fc dt) = 0.927, "
    "y <- decay*y + (1-decay)*x.")

# ---------------------------------------------------------------- 8 how to get A and B
s = deck.add_slide()
header(s, "Find A and B with three test runs", step=4)
s.text(0.6, 1.75, 12.1, 0.8,
       "No matrix exponential needed: run the ODE over one step dt from three simple starts. "
       "By linearity every other start is a combination of these three.",
       size=18, color=INK)
runs3 = [("Run 1", "start (p, v) = (1, 0), x = 0", "end state = first column of A",
          "a11, a21"),
         ("Run 2", "start (p, v) = (0, 1), x = 0", "end state = second column of A",
          "a12, a22"),
         ("Run 3", "start (p, v) = (0, 0), x = 1", "end state = B",
          "b1, b2")]
for i, (t1, t2, t3, t4) in enumerate(runs3):
    x = 0.6 + i * 4.1
    s.box(x, 2.85, 3.85, 2.55, fill=MIST, geom="roundRect", radius=6000, name=f"{t1} card",
          paras=[{"runs": [{"text": t1, "bold": True}], "space_after": 8},
                 {"runs": [t2], "space_after": 8},
                 {"runs": [m("⇓", color=RED)], "space_after": 8},
                 {"runs": [t3]}], anchor="t", inset=(0.25, 0.25, 0.25, 0.1), size=17, color=INK)
    s.box(x + 0.9, 5.65, 2.05, 0.6, fill=RED, geom="roundRect", radius=30000,
          paras=[{"runs": [{"text": t4, "bold": True}], "align": "c"}], size=17, color=WHITE,
          font=deck.code_font, name=f"{t1} result")
s.text(0.6, 6.5, 12.1, 0.5, "Values for fc = 12 kHz, Q = 0.707, dt = 1 µs are in the speaker notes.",
       size=14, color=GREY, italic=True)
s.notes_text(
    "Superposition: new = p_old*(run 1) + v_old*(run 2) + x*(run 3). That is exactly A*state + B*x.\n"
    "Values (from the reference code): a11 = 0.997257, a12 = 9.476e-7 s, a21 = -5387.19 1/s, "
    "a22 = 0.896212, b1 = 0.0027428, b2 = 5387.19 1/s.\n"
    "Sanity check in class: a11 + b1 = 1 and a21 + b2 = 0, i.e. a constant input x = y is "
    "a fixed point (DC gain 1).")

# ---------------------------------------------------------------- 9 RK4 method
s = deck.add_slide()
header(s, "Runge-Kutta 4: test the slope before you step", step=5)
s.picture(os.path.join(IMG, "rk4.png"), 0.45, 1.6, w=6.1,
          name="RK4 slopes", descr="One RK4 step for y' = y with h = 1: four slopes, "
          "RK4 lands at 2.7083, exact 2.7183, Euler 2.000")
stepper = s.link(STEPPER_URL)
s.box(0.6, 6.3, 5.8, 0.62, fill=MIST, geom="roundRect", radius=30000, name="Stepper link",
      paras=[{"runs": [{"text": "Try it: ", "bold": True},
                       {"text": "Butterworth filter stepper", "link_rid": stepper, "color": RED,
                        "bold": True},
                       " · design, then step by step"]}],
      anchor="m", inset=(0.25, 0.05, 0.2, 0.05), size=14, color=INK)
s.text(6.9, 1.6, 5.85, 0.45, {"runs": [{"text": "One substep of length h for y′ = f(t, y)",
                                        "bold": True}]}, size=18, color=RED)
rk_rows = [([m("k"), sub("1"), m(" = f(t, y)")], "slope at the start (Euler stops here)"),
           ([m("k"), sub("2"), m(" = f(t + h/2, y + h/2 · k"), sub("1"), m(")")],
            "half a step with k₁, slope in the middle"),
           ([m("k"), sub("3"), m(" = f(t + h/2, y + h/2 · k"), sub("2"), m(")")],
            "middle again, reached with the better k₂"),
           ([m("k"), sub("4"), m(" = f(t + h, y + h · k"), sub("3"), m(")")],
            "full step with k₃, slope at the end")]
paras = []
for runs, why in rk_rows:
    paras.append({"runs": runs, "space_after": 0})
    paras.append({"runs": [{"text": why, "italic": True, "color": GREY, "size": 13}],
                  "space_after": 5})
s.text(6.9, 2.05, 5.85, 2.75, paras, size=18, color=INK)
s.box(6.9, 4.8, 5.85, 0.72, fill=MIST, geom="roundRect", radius=8000, name="RK4 update",
      paras=[{"runs": [m("y"), sub("new"), m(" = y + h/6 · (k"), sub("1"), m(" + 2k"), sub("2"),
                       m(" + 2k"), sub("3"), m(" + k"), sub("4"), m(")")], "align": "c"}],
      size=20, color=INK)
s.text(6.9, 5.65, 5.85, 0.35, {"runs": [{"text": "Error of a11 after 1 µs, ω₀h = 0.075 / substeps",
                                         "bold": True}]}, size=13, color=INK)
err_rows = [("substeps", "Euler", "RK4"), ("1", "2.7 · 10⁻³", "2.5 · 10⁻¹⁰"),
            ("10", "2.6 · 10⁻⁴", "1.3 · 10⁻¹³"), ("100", "2.5 · 10⁻⁵", "2 · 10⁻¹⁶")]
for r, (a, b, c) in enumerate(err_rows):
    y = 6.02 + r * 0.33
    fill = INK if r == 0 else (MIST if r % 2 else WHITE)
    col = WHITE if r == 0 else INK
    for k, (txt, x, w) in enumerate(((a, 6.9, 1.45), (b, 8.35, 2.2), (c, 10.55, 2.2))):
        s.box(x, y, w, 0.33, fill=fill,
              paras=[{"runs": [{"text": txt, "bold": r == 0 or (r == 3 and k == 2)}],
                      "align": "l" if k == 0 else "r"}],
              size=14, color=col, inset=(0.12, 0, 0.12, 0), name=f"RK4 table r{r}c{k}")
s.notes_text(
    "Euler takes the slope at the start and walks straight on; on a curved solution it falls "
    "behind (here 2.000 instead of e = 2.718). RK4 probes the slope three more times inside the "
    "step, each probe reached with the previous slope, and averages them with weights 1-2-2-1 "
    "(Simpson's rule). For y' = y, h = 1 it lands at 2.7083.\n"
    "Order: the error of Euler shrinks like h, the error of RK4 like h^4. Table: 10x more substeps "
    "-> Euler 10x better, RK4 10^4x better until double precision (1e-16) is reached. "
    "That is why 100 RK4 substeps of 10 ns give A and B to all printed digits "
    "(reference: matrix exponential expm(M dt)).\n"
    "For the filter y is the vector (p, v) and f returns (v, w0^2 (x - p) - w0/Q v); "
    "every k then has a p and a v component: k1p, k1v, ... on the next slide.")

# ---------------------------------------------------------------- 10 RK4 code
s = deck.add_slide()
header(s, "Each test run: integrate the ODE with RK4", step=5)
s.code(0.6, 1.65, 12.1, 4.45, function_source("static void integrate_biquad_ode")
       .replace("static void integrate_biquad_ode(double w0, double Q, double dt, double input, double *position, double *velocity)",
                "static void integrate_biquad_ode(double w0, double Q, double dt,\n"
                "        double input, double *position, double *velocity)"),
       size=10.5, highlight=(9, 10))
chips = [("Highlighted", "the two state equations of step 3, at the start of a substep"),
         ("k2 … k4", "the same slopes twice in the middle and once at the end"),
         ("100 × 10 ns", "runs 3× per filter at start-up, never in the 1 MHz loop")]
for i, (t1, t2) in enumerate(chips):
    s.box(0.6 + i * 4.1, 6.3, 3.85, 0.85, fill=MIST, geom="roundRect", radius=10000,
          name=f"Guide {i + 1}", paras=[{"runs": [{"text": t1 + ": ", "bold": True}, t2]}],
          anchor="m", inset=(0.2, 0.05, 0.2, 0.05), size=14, color=INK)
s.notes_text(
    "RK4 is the classic 4th-order Runge-Kutta. Any accurate ODE solver would do: it is "
    "called three times per filter when the filter is designed, never in the 1 MHz loop.\n"
    "Ask the students: why double here and float in the loop? The coefficients are close "
    "to 1 (a11 = 0.99726) and small differences matter; computing them in float would lose digits.")

# ---------------------------------------------------------------- 10 design function
s = deck.add_slide()
header(s, "The design function: three runs, then reset", step=5)
design_lines = function_source("static void design_biquad_section").replace(
    "static void design_biquad_section(BiquadSection *section, double f0, double Q, double dt)",
    "static void design_biquad_section(\n"
    "        BiquadSection *section,\n"
    "        double f0, double Q, double dt)").split("\n")
split_at = design_lines.index("    /* start (0, 1), no input -> second column of A */")
s.code(0.6, 1.65, 6.0, 4.5, "\n".join(design_lines[:split_at]), size=12,
       highlight=tuple(range(9, 15)))
s.code(6.75, 1.65, 6.0, 4.5, "\n".join(design_lines[split_at:]), size=12)
chips = [("ω₀ = 2π f₀", "the factor 2π lives here only"),
         ("three blocks", "= the three test runs (first one highlighted)"),
         ("at the end", "the filter starts at rest, (p, v) = (0, 0)")]
for i, (t1, t2) in enumerate(chips):
    s.box(0.6 + i * 4.1, 6.3, 3.85, 0.85, fill=MIST, geom="roundRect", radius=10000,
          name=f"Design note {i + 1}", paras=[{"runs": [{"text": t1 + ": ", "bold": True}, t2]}],
          anchor="m", inset=(0.2, 0.05, 0.2, 0.05), size=14, color=INK)
s.notes_text(
    "Called once per filter: design_biquad_section(&section, 12000.0, 1/sqrt(2), 1e-6).\n"
    "Common mistake: forgetting the reset at the end. Then the filter starts with whatever "
    "was in memory (static arrays are zero, stack variables are not).")

# ---------------------------------------------------------------- 11 step function
s = deck.add_slide()
header(s, "The step function: runs a million times per second", step=5)
s.code(0.6, 1.7, 12.1, 1.6, function_source("static float biquad_section_step"),
       size=11, highlight=(3, 5))
s.box(0.6, 3.65, 5.9, 2.6, fill="FCE8EB", geom="roundRect", radius=6000, name="Bug card",
      paras=[{"runs": [{"text": "The classic bug", "bold": True}], "space_after": 6},
             {"runs": ["Writing ", {"text": "position = …", "font": deck.code_font},
                       " first and then using it for the velocity mixes the new position into "
                       "the old state."], "space_after": 6},
             {"runs": ["Result: still DC gain 1, but 3.0\u00a0% overshoot instead of 4.3\u00a0%, a "
                       "different filter that looks plausible."]}],
      anchor="t", inset=(0.25, 0.2, 0.25, 0.15), size=16, color=INK)
card(s, 6.85, 3.65, 5.85, 2.6, "Cost per step", [
    {"runs": ["6 multiplications, 4 additions in float: the ESP32 FPU does this in tens of "
              "nanoseconds."], "space_after": 6},
    {"runs": ["Order 4 = two calls in series (task b)."]}], size=16, name="Cost card")
s.notes_text(
    "Line 3 computes the new position into a separate variable; line 5 stores it only after "
    "the velocity has been updated with the OLD position.\n"
    "Measured with the reference A, B: correct order 4.32 % overshoot at 59 us; wrong order "
    "3.03 % overshoot. Both settle at 1, so a DC test alone would not catch the bug.")

# ---------------------------------------------------------------- 12 using it
s = deck.add_slide()
header(s, "Putting it together on the 1 MHz grid", step=5)
s.code(0.6, 1.7, 7.4, 4.0,
       "BiquadSection section;\n"
       "\n"
       "/* once: f0 = fc = 12 kHz, Q = 1/sqrt(2), dt = 1 us */\n"
       "design_biquad_section(&section, 12000.0, 1.0 / sqrt(2.0), 1e-6);\n"
       "\n"
       "for (long fine_index = 0; fine_index < total_points; fine_index++) {\n"
       "    float x = analog_input(fine_index);  /* test signal */\n"
       "    float y = biquad_section_step(&section, x);\n"
       "    if (fine_index % decimation == 0) {\n"
       "        adc_sample = y;                  /* ADC */\n"
       "    }\n"
       "}", size=12, highlight=(4, 8))
s.text(0.6, 5.9, 7.4, 1.0,
       "Simplified from run_all_measurements(): the real program runs 16 filters "
       "(4 signals × 4 orders) and both ADC rates in this one loop.",
       size=15, color=GREY, italic=True)
s.text(8.35, 1.7, 4.4, 0.45, {"runs": [{"text": "Three rules", "bold": True}]}, size=20, color=RED)
for i, (t1, t2) in enumerate([("dt matches the grid", "design with 1e-6 if you step every 1 µs"),
                              ("one struct per signal", "never share a filter state between two inputs"),
                              ("design once, step often", "no RK4, no sin/exp in the loop")]):
    y = 2.3 + i * 1.5
    s.box(8.35, y, 0.5, 0.5, fill=RED, geom="ellipse", name=f"Rule badge {i + 1}",
          paras=[{"runs": [{"text": str(i + 1), "bold": True}], "align": "c"}], size=15,
          color=WHITE, inset=(0, 0, 0, 0))
    s.text(9.05, y - 0.02, 3.7, 1.3, [{"runs": [{"text": t1, "bold": True}], "space_after": 2},
                                      t2], size=16, color=INK)
s.notes_text(
    "analog_input() and adc_sample are placeholders for the test-signal formulas and the "
    "tone meters in the real code.\n"
    "decimation = 1 MHz / fs = 40 at 25 kHz, 20 at 50 kHz.")

# ---------------------------------------------------------------- 13 verify
s = deck.add_slide()
header(s, "Verify: does the code match the theory?", step=6)
s.picture(os.path.join(IMG, "step.png"), 0.45, 1.65, w=6.5,
          name="Step response", descr="Unit step response, exact step vs Euler")
s.text(7.25, 1.7, 5.5, 0.45, {"runs": [{"text": "Gain of a sine through the C filter", "bold": True}]},
       size=18, color=RED)
rows = [("f", "simulated", "theory"), ("1 kHz", "0.00 dB", "0.00 dB"),
        ("6.5 kHz", "−0.36 dB", "−0.36 dB"), ("10.5 kHz", "−2.01 dB", "−2.00 dB"),
        ("12 kHz", "−3.01 dB", "−3.01 dB"), ("18.5 kHz", "−8.23 dB", "−8.23 dB"),
        ("24 kHz", "−12.31 dB", "−12.30 dB")]
for r, (a, b, c) in enumerate(rows):
    y = 2.25 + r * 0.5
    fill = INK if r == 0 else (MIST if r % 2 else WHITE)
    col = WHITE if r == 0 else INK
    for k, (txt, x, w) in enumerate(((a, 7.25, 1.6), (b, 8.85, 1.95), (c, 10.8, 1.95))):
        s.box(x, y, w, 0.5, fill=fill, paras=[{"runs": [{"text": txt, "bold": r == 0 or (r == 4 and k)}],
                                              "align": "l" if k == 0 else "r"}],
              size=15, color=col, inset=(0.15, 0, 0.15, 0), name=f"Table r{r}c{k}")
s.text(7.25, 5.85, 5.5, 1.1, [
    {"runs": ["Step response: 4.32 % overshoot = ", m("e"), sup("−π"),
              ", the textbook value for ", m("Q = 1/√2"), "."]}], size=16, color=INK)
s.notes_text(
    "Table: steady-state amplitude of a sine (after 0.1 s settling) through "
    "biquad_section_step, compared with 1/sqrt(1+(f/fc)^4). Max deviation 0.03 dB, from "
    "the zero-order hold of the 1 us grid.\n"
    "The program of 5.3 prints the same comparison as 'alias of f_d' vs 'theory |H(f_d)|' "
    "(-8.2 dB at 18.5 kHz for order 2).\n"
    "Overshoot of a 2nd-order system: exp(-pi*zeta/sqrt(1-zeta^2)) with zeta = 1/(2Q) = 0.707 "
    "-> exp(-pi) = 4.32 %.")

# ---------------------------------------------------------------- 14 pitfalls
s = deck.add_slide()
header(s, "Five bugs we see every year", kicker="CHECKLIST")
bugs = [("Hz instead of rad/s", "ω₀ = 2π f₀. Without 2π the filter sits at 1.9 kHz.", "−3 dB at 12 kHz?"),
        ("Update order", "Velocity must use the old position.", "overshoot 4.3 %?"),
        ("Float design", "a11 = 0.99726 needs double while computing A, B.", "DC gain exactly 1?"),
        ("Wrong dt", "Designed for 1 µs, stepped every 20 µs: wrong fc.", "dt = 1 / grid rate?"),
        ("Shared state", "Two signals through one struct mix their histories.", "one struct per input?")]
for i, (t1, t2, t3) in enumerate(bugs):
    y = 1.75 + i * 1.03
    s.box(0.6, y, 0.6, 0.6, fill=RED, geom="ellipse", name=f"Bug badge {i + 1}",
          paras=[{"runs": [{"text": "!", "bold": True}], "align": "c"}], size=20, color=WHITE,
          inset=(0, 0, 0, 0))
    s.text(1.45, y - 0.02, 3.4, 0.7, {"runs": [{"text": t1, "bold": True}]}, size=18, color=INK,
           anchor="m")
    s.text(4.85, y - 0.02, 5.0, 0.7, t2, size=16, color=INK, anchor="m")
    s.box(10.05, y + 0.02, 2.7, 0.56, fill=MIST, geom="roundRect", radius=30000,
          name=f"Check {i + 1}", paras=[{"runs": [t3], "align": "c"}], size=14, color=STEEL)
s.text(10.05, 6.95, 2.7, 0.35, "quick check", size=12, color=GREY, italic=True, align="c")
s.notes_text(
    "Each check is one line in the program output: gain at fc, step overshoot, DC gain.\n"
    "Hz vs rad/s: using w0 = 12000 instead of 2*pi*12000 puts the cut-off at 12000/(2 pi) = 1.9 kHz.")

# ---------------------------------------------------------------- 15 4th order
s = deck.add_slide()
header(s, "Your turn: 4th order = two sections in series", kicker="TASK 5.3 b")
xs = [0.9, 3.85, 7.35, 10.85]
s.text(xs[0] - 0.3, 2.35, 1.2, 0.6, {"runs": [m("x", size=28)], "align": "c"}, color=INK)
for i, (lab, q) in enumerate((("section 1", "Q₁"), ("section 2", "Q₂"))):
    x = 2.45 + i * 3.5
    s.box(x, 1.95, 2.7, 1.4, fill=RED if i == 0 else STEEL, geom="roundRect", radius=10000,
          shadow=True, name=f"Section {i + 1}",
          paras=[{"runs": [{"text": lab, "bold": True}], "align": "c"},
                 {"runs": [m(f"f₀ = f"), sub("c"), m(f",  {q}")], "align": "c"}],
          size=18, color=WHITE)
s.arrow(1.3, 2.65, 2.4, 2.65, w=2.25)
s.arrow(5.2, 2.65, 5.9, 2.65, w=2.25)
s.arrow(8.7, 2.65, 9.8, 2.65, w=2.25)
s.text(9.9, 2.35, 1.0, 0.6, {"runs": [m("y", size=28)]}, color=INK)
s.box(0.6, 3.9, 6.0, 1.3, fill=MIST, geom="roundRect", radius=8000, name="Q formula",
      paras=[{"runs": [m("Q"), sub("k"), m(" = 1 / (2 sin((2k − 1) π / (2n)))")], "align": "c"},
             {"runs": [m("k = 1, 2   n = 4")], "align": "c"}], size=22, color=INK)
s.text(7.0, 3.9, 5.75, 3.0, [
    {"runs": ["Both sections have the same ", m("f"), sub("0"), m(" = f"), sub("c"), "; only Q differs."],
     "bullet": True, "space_after": 8},
    {"runs": ["One sharp section (high Q) and one soft one combine to ",
              m("1/√(1 + (f/f"), sub("c"), m(")"), sup("8"), m(")"), "."], "bullet": True,
     "space_after": 8},
    {"runs": ["In code: design two sections, call the step function twice in a row."],
     "bullet": True}], size=17, color=INK)
s.text(0.6, 5.5, 6.0, 1.2, [{"runs": [{"text": "Check: ", "bold": True},
                                       "−3.01 dB at 12 kHz, −44.7 dB at 43.5 kHz."]}],
       size=17, color=INK)
s.notes_text(
    "Answer (do not show before the students tried): Q1 = 1/(2 sin(pi/8)) = 1.307, "
    "Q2 = 1/(2 sin(3 pi/8)) = 0.541. Order of the sections does not matter mathematically; "
    "in a real circuit the low-Q section usually comes first to limit internal peaking.\n"
    "Product of the two section magnitudes equals 1/sqrt(1+(f/fc)^8): the poles of both "
    "sections lie on the circle at ±112.5° and ±157.5°.")

# ---------------------------------------------------------------- 16 summary
s = deck.add_slide(bg=DARK)
s.text(0.8, 0.7, 11.5, 0.9, "The recipe in one slide", size=36, bold=True, color=WHITE,
       font=deck.head_font, name="Title")
recipe = [("1", "Specify", "|H|, ω₀ = 2π f_c, Q = 1/√2"),
          ("2", "ODE", "y″ + (ω₀/Q) y′ + ω₀² y = ω₀² x"),
          ("3", "State", "(p, v) in a struct"),
          ("4", "Exact step", "A, B from three test runs"),
          ("5", "C code", "design once, step every µs"),
          ("6", "Verify", "−3.01 dB at f_c, 4.3 % overshoot")]
for i, (n_, t1, t2) in enumerate(recipe):
    col, row = i % 2, i // 2
    x = 0.8 + col * 6.1
    y = 2.0 + row * 1.45
    s.box(x, y, 0.65, 0.65, fill=RED, geom="ellipse", name=f"Recipe badge {n_}",
          paras=[{"runs": [{"text": n_, "bold": True}], "align": "c"}], size=20, color=WHITE,
          inset=(0, 0, 0, 0))
    s.text(x + 0.9, y - 0.05, 4.9, 0.45, {"runs": [{"text": t1, "bold": True}]}, size=20,
           color=WHITE)
    s.text(x + 0.9, y + 0.4, 4.9, 0.5, t2, size=16, color="C9D1D9")
s.text(0.8, 6.45, 11.7, 0.6,
       "Outlook, Sheet 10: a digital filter for the microcontroller itself, designed directly in z.",
       size=15, color="9AA5AE", italic=True)
s.notes_text(
    "Distinguish clearly: here we simulate an analog filter (exact step of an ODE). On Sheet 10 "
    "the filter is digital from the start (bilinear transform, biquad difference equation) and "
    "runs at the ADC rate on the ESP32.")

deck.save(OUT)
print("wrote", OUT, "with", len(deck.slides), "slides")
