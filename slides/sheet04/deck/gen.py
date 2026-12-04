import math, os
import os.path
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "project", "slides")
TEAL, ORANGE, INK, MUTED, LINE = "#1E7A6F", "#D9701A", "#1B2A41", "#8A94A6", "#CDD4DF"
FOOT = '<div class="foot"><p>DSP · Sheet 4 · Sampling</p><p class="pg"></p></div>'

def path(pts):
    return "M" + " L".join(f"{x:.1f} {y:.1f}" for x, y in pts)

def svg(w, h, body, label):
    return (f'<svg aria-label="{label}" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
            f'xmlns="http://www.w3.org/2000/svg">{body}</svg>')

def slide(sid, inner, notes, cls="", trans="fade"):
    c = f' class="{cls}"' if cls else ""
    html = f'<section id="{sid}"{c} data-transition="{trans}">\n{inner}\n{FOOT}\n<aside>{notes}</aside>\n</section>\n'
    with open(os.path.join(OUT, sid + ".html"), "w") as f:
        f.write(html)

def head(eyebrow, title, lead=None):
    s = f'<div class="head"><p class="eyebrow">{eyebrow}</p><h2>{title}</h2>'
    if lead:
        s += f'<p class="lead">{lead}</p>'
    return s + '</div>'

# ---------------------------------------------------------------- figures
def fig_twosteps():
    W, H = 960, 440
    x0, x1, yc, A = 40, 930, 220, 160
    f = lambda t: math.sin(2 * math.pi * 1.3 * t + 0.4) * 0.8 + 0.25 * math.sin(2 * math.pi * 3.1 * t)
    curve = [(x0 + (x1 - x0) * i / 400, yc - A * f(i / 400)) for i in range(401)]
    b = ""
    levels = 8
    for k in range(levels + 1):
        y = yc - A + 2 * A * k / levels
        b += f'<line x1="{x0}" y1="{y:.1f}" x2="{x1}" y2="{y:.1f}" stroke="{LINE}" stroke-width="2" stroke-dasharray="6 8"/>'
    b += f'<path d="{path(curve)}" fill="none" stroke="{TEAL}" stroke-width="5"/>'
    n = 16
    for i in range(n + 1):
        t = i / n
        x = x0 + (x1 - x0) * t
        y = yc - A * f(t)
        q = round((y - (yc - A)) / (2 * A / levels)) * (2 * A / levels) + (yc - A)
        b += f'<line x1="{x:.1f}" y1="{yc}" x2="{x:.1f}" y2="{y:.1f}" stroke="{ORANGE}" stroke-width="3"/>'
        b += f'<circle cx="{x:.1f}" cy="{y:.1f}" r="9" fill="{ORANGE}"/>'
        b += f'<rect x="{x-14:.1f}" y="{q-4:.1f}" width="28" height="8" fill="{INK}"/>'
    b += f'<line x1="{x0}" y1="{yc}" x2="{x1}" y2="{yc}" stroke="{MUTED}" stroke-width="2"/>'
    return svg(W, H, b, "A continuous signal (teal), its samples at equal time steps (orange) and the nearest quantisation level of each sample (dark bars)")

def fig_axes():
    W, H = 1600, 340
    x0, x1 = 80, 1520
    b = ""
    for i, y in enumerate([60, 180, 300]):
        b += f'<line x1="{x0}" y1="{y}" x2="{x1}" y2="{y}" stroke="{INK}" stroke-width="3"/>'
        for k in range(5):
            x = x0 + (x1 - x0) * k / 4
            b += f'<line x1="{x}" y1="{y-12}" x2="{x}" y2="{y+12}" stroke="{INK}" stroke-width="3"/>'
    xm = x0 + (x1 - x0) / 2
    b += f'<rect x="{x0}" y="20" width="{xm-x0}" height="300" fill="{TEAL}" opacity="0.10"/>'
    b += f'<line x1="{xm}" y1="20" x2="{xm}" y2="320" stroke="{ORANGE}" stroke-width="4" stroke-dasharray="10 8"/>'
    return svg(W, H, b, "Three aligned frequency axes: analog frequency in hertz, normalised frequency f over fs, and angular digital frequency in radians per sample")

def fig_alias():
    W, H = 1000, 420
    x0, x1, yc, A = 30, 970, 210, 150
    fs = 1.0
    fsig = 0.9            # cycles per sample
    N = 12
    T = N
    b = f'<line x1="{x0}" y1="{yc}" x2="{x1}" y2="{yc}" stroke="{MUTED}" stroke-width="2"/>'
    hi = [(x0 + (x1 - x0) * i / 1200, yc - A * math.cos(2 * math.pi * fsig * T * i / 1200)) for i in range(1201)]
    lo = [(x0 + (x1 - x0) * i / 600, yc - A * math.cos(2 * math.pi * (1 - fsig) * T * i / 600)) for i in range(601)]
    b += f'<path d="{path(hi)}" fill="none" stroke="{TEAL}" stroke-width="3" opacity="0.75"/>'
    b += f'<path d="{path(lo)}" fill="none" stroke="{ORANGE}" stroke-width="5" stroke-dasharray="14 10"/>'
    for n in range(N + 1):
        x = x0 + (x1 - x0) * n / N
        y = yc - A * math.cos(2 * math.pi * fsig * n)
        b += f'<circle cx="{x:.1f}" cy="{y:.1f}" r="11" fill="{INK}"/>'
    return svg(W, H, b, "A fast sine at 0.9 fs (thin teal) sampled 12 times; the samples (dark dots) lie exactly on a slow sine at 0.1 fs (dashed orange)")

def fig_fold():
    W, H = 600, 420
    x0, x1, y0, y1 = 50, 570, 370, 50
    b = f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="{INK}" stroke-width="3"/>'
    b += f'<line x1="{x0}" y1="{y0}" x2="{x0}" y2="{y1-10}" stroke="{INK}" stroke-width="3"/>'
    # f from 0..2 fs mapped to x; alias from 0..fs/2 mapped to y
    pts = []
    for i in range(401):
        f = 2.0 * i / 400
        r = f % 1.0
        a = min(r, 1 - r)
        pts.append((x0 + (x1 - x0) * f / 2.0, y0 - (y0 - y1) * a / 0.5))
    b += f'<path d="{path(pts)}" fill="none" stroke="{ORANGE}" stroke-width="5"/>'
    for k in range(1, 5):
        x = x0 + (x1 - x0) * k / 4
        b += f'<line x1="{x}" y1="{y0}" x2="{x}" y2="{y1}" stroke="{LINE}" stroke-width="2" stroke-dasharray="6 8"/>'
    # example: f = 0.9 fs
    xf = x0 + (x1 - x0) * 0.9 / 2
    ya = y0 - (y0 - y1) * 0.1 / 0.5
    b += f'<circle cx="{xf:.1f}" cy="{ya:.1f}" r="10" fill="{TEAL}"/>'
    return svg(W, H, b, "Folding diagram: apparent frequency versus true frequency is a triangle wave between 0 and fs/2")

def fig_aaf():
    W, H = 1100, 420
    x0, x1, y0, y1 = 40, 1060, 370, 40
    fsx = lambda f: x0 + (x1 - x0) * f / 1.2   # f in units of fs
    b = f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="{INK}" stroke-width="3"/>'
    # signal band 0..0.3 fs
    band = [(fsx(0), y0)] + [(fsx(0.3 * i / 50), y0 - 220 - 30 * math.sin(i / 50 * 3)) for i in range(51)] + [(fsx(0.3), y0)]
    b += f'<path d="{path(band)} Z" fill="{TEAL}" opacity="0.35"/>'
    # unwanted component at 0.75 fs
    b += f'<line x1="{fsx(0.75)}" y1="{y0}" x2="{fsx(0.75)}" y2="{y0-200}" stroke="{INK}" stroke-width="8"/>'
    # its alias at 0.25 fs (dashed)
    b += f'<line x1="{fsx(0.25)}" y1="{y0}" x2="{fsx(0.25)}" y2="{y0-200}" stroke="{ORANGE}" stroke-width="8" stroke-dasharray="14 10"/>'
    # filter magnitude: flat to 0.35 fs, rolls off
    flt = []
    for i in range(301):
        f = 1.2 * i / 300
        g = 1 / math.sqrt(1 + (f / 0.38) ** 10)
        flt.append((fsx(f), y0 - 300 * g))
    b += f'<path d="{path(flt)}" fill="none" stroke="{ORANGE}" stroke-width="5"/>'
    b += f'<line x1="{fsx(0.5)}" y1="{y0}" x2="{fsx(0.5)}" y2="{y1}" stroke="{INK}" stroke-width="3" stroke-dasharray="10 8"/>'
    b += f'<line x1="{fsx(1.0)}" y1="{y0}" x2="{fsx(1.0)}" y2="{y1}" stroke="{MUTED}" stroke-width="3" stroke-dasharray="4 8"/>'
    return svg(W, H, b, "Spectrum: wanted band below fs/2, an unwanted tone at 0.75 fs whose alias would land at 0.25 fs, and an analog low-pass that removes the tone before sampling")

def fig_sar():
    W, H = 900, 420
    x0, x1, y0, y1 = 50, 870, 380, 40
    vin = 0.6431
    b = f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="{INK}" stroke-width="3"/>'
    yv = y0 - (y0 - y1) * vin
    b += f'<line x1="{x0}" y1="{yv:.1f}" x2="{x1}" y2="{yv:.1f}" stroke="{TEAL}" stroke-width="4" stroke-dasharray="12 8"/>'
    code, pts = 0.0, []
    steps = 8
    for k in range(steps):
        trial = code + 2 ** -(k + 1)
        xs = x0 + (x1 - x0) * k / steps
        xe = x0 + (x1 - x0) * (k + 1) / steps
        y = y0 - (y0 - y1) * trial
        pts += [(xs, y), (xe, y)]
        keep = trial <= vin
        b += f'<circle cx="{(xs+xe)/2:.1f}" cy="{y:.1f}" r="10" fill="{ORANGE if keep else INK}"/>'
        if keep:
            code = trial
    b = b + f'<path d="{path(pts)}" fill="none" stroke="{ORANGE}" stroke-width="4"/>'
    return svg(W, H, b, "Successive approximation: the DAC trial voltage halves its step each clock and converges on the held input voltage")

def fig_timer():
    W, H = 1100, 380
    x0, x1, y0, y1 = 40, 1060, 300, 50
    b = f'<line x1="{x0}" y1="{y0}" x2="{x1}" y2="{y0}" stroke="{INK}" stroke-width="3"/>'
    yt = y1
    b += f'<line x1="{x0}" y1="{yt}" x2="{x1}" y2="{yt}" stroke="{ORANGE}" stroke-width="3" stroke-dasharray="10 8"/>'
    P = 4
    pts = []
    for p in range(P):
        xs = x0 + (x1 - x0) * p / P
        xe = x0 + (x1 - x0) * (p + 1) / P
        pts += [(xs, y0), (xe, yt), (xe, y0)]
        b += f'<line x1="{xe}" y1="{y0+10}" x2="{xe}" y2="{y0+60}" stroke="{TEAL}" stroke-width="6"/>'
        b += f'<path d="M{xe-12} {y0+30} L{xe} {y0+10} L{xe+12} {y0+30}" fill="none" stroke="{TEAL}" stroke-width="5"/>'
    b += f'<path d="{path(pts)}" fill="none" stroke="{INK}" stroke-width="4"/>'
    return svg(W, H, b, "Timer1 counter in CTC mode: a sawtooth that counts up to OCR1A, resets to zero and fires the compare-match interrupt at every reset")

def fig_logic():
    W, H = 1100, 330
    x0, x1 = 40, 1060
    b = ""
    per = 200      # µs between samples (toggle)
    isr = 110
    span = 1000.0
    sx = lambda t: x0 + (x1 - x0) * t / span
    # D0: toggles every 200 us
    pts, lvl = [], 0
    for k in range(6):
        ta = k * per
        y = 100 if lvl else 40
        pts += [(sx(ta), y), (sx(min(ta + per, span)), y)]
        lvl ^= 1
    # vertical joins
    p = "M" + " L".join(f"{x:.1f} {y}" for x, y in pts)
    b += f'<path d="{p}" fill="none" stroke="{ORANGE}" stroke-width="5"/>'
    # D1 pulses
    d1 = []
    for k in range(5):
        ta = k * per
        d1 += [(sx(ta), 260), (sx(ta), 200), (sx(ta + isr), 200), (sx(ta + isr), 260), (sx(ta + per), 260)]
    b += f'<path d="{path(d1)}" fill="none" stroke="{TEAL}" stroke-width="5"/>'
    b += f'<line x1="{sx(0)}" y1="300" x2="{sx(per)}" y2="300" stroke="{INK}" stroke-width="3"/>'
    b += f'<line x1="{sx(0)}" y1="290" x2="{sx(0)}" y2="310" stroke="{INK}" stroke-width="3"/>'
    b += f'<line x1="{sx(per)}" y1="290" x2="{sx(per)}" y2="310" stroke="{INK}" stroke-width="3"/>'
    return svg(W, H, b, "Logic analyzer traces: D0 toggles at every sample, D1 is high while the interrupt service routine runs")

def fig_crank():
    W, H = 1600, 300
    x0, x1 = 30, 1570
    b = ""
    teeth = 60
    span_teeth = 70     # show 70 tooth positions incl. one gap
    sx = lambda k: x0 + (x1 - x0) * k / span_teeth
    pts = []
    for k in range(span_teeth):
        m = (k + 20) % 60
        if m >= 58:
            pts += [(sx(k), 140), (sx(k + 1), 140)]
        else:
            pts += [(sx(k), 140), (sx(k), 40), (sx(k + 0.5), 40), (sx(k + 0.5), 140), (sx(k + 1), 140)]
    b += f'<path d="{path(pts)}" fill="none" stroke="{INK}" stroke-width="3"/>'
    # gap highlight
    kg = 38   # (38+20)%60 = 58
    b += f'<rect x="{sx(kg):.1f}" y="20" width="{sx(kg+2)-sx(kg):.1f}" height="140" fill="{ORANGE}" opacity="0.25"/>'
    # cam level: high for 0..180 deg of a 720 cycle -> here: tooth 0 after gap = kg+2
    k0 = kg + 2
    cam = [(sx(0), 260), (sx(k0), 260), (sx(k0), 200), (sx(min(k0 + 30, span_teeth)), 200), (sx(min(k0+30, span_teeth)), 260), (sx(span_teeth), 260)]
    b += f'<path d="{path(cam)}" fill="none" stroke="{TEAL}" stroke-width="5"/>'
    b += f'<line x1="{sx(k0):.1f}" y1="10" x2="{sx(k0):.1f}" y2="290" stroke="{ORANGE}" stroke-width="3" stroke-dasharray="8 8"/>'
    return svg(W, H, b, "60-2 crank signal with the gap of two missing teeth highlighted and the cam signal below; tooth 0 follows the gap")

def lbl(text, x, y, cls="", w=300, extra=""):
    return f'<p class="lbl {cls}" style="left:{x}px;top:{y}px;width:{w}px;{extra}">{text}</p>'

# ---------------------------------------------------------------- slides
slide("cover", '''<p class="eyebrow">Digital Signal Processing · Exercise Sheet 4</p>
<h1>Sampling, ADCs and<br>timer-driven acquisition</h1>
<p class="lead">Sampling theorem · Uno and ESP32 converters · quantisation and jitter · interrupts, timers and the crank-angle domain</p>''',
"Sheet 4 goes with Chapter 4 of the script (sampling and quantisation). Today: what happens to a signal between the sensor and the array in RAM, which numbers limit it, and how the programs in the Wokwi for VS Code workspace sheet04.code-workspace are built.",
cls="cover")

slide("roadmap", head("Roadmap", "Four exercises, one question: how good is the number in RAM?") + '''
<div style="display:grid;grid-template-columns:repeat(2,1fr);gap:32px">
<div class="card in" style="--i:0"><p class="tag">4.1 · paper</p><h3>Quantisation and jitter budget</h3><p class="small">SNR rule, LSB size, bits for the knock sensor, processing gain, jitter limit</p></div>
<div class="card in" style="--i:1"><p class="tag">4.2 · Wokwi Uno</p><h3>Timer-driven ADC sampling</h3><p class="small">Timer1 CTC at 5 kHz, an ISR that samples, the logic analyzer as a stopwatch</p></div>
<div class="card in" style="--i:2"><p class="tag">4.3 · Wokwi ESP32</p><h3>Quantisation noise and jitter</h3><p class="small">Measure SNR against 6.02 N + 1.76 dB and against the jitter formula, then ENOB</p></div>
<div class="card in" style="--i:3"><p class="tag">4.4 · Wokwi ESP32</p><h3>Time vs crank-angle domain</h3><p class="small">Edges of the 60-2 wheel give the angle, two interpolations resample the signal</p></div>
</div>''',
"4.1 is the theory on paper; 4.2 to 4.4 are the three projects sheet04_adc, sheet04_quant and sheet04_angle in the Wokwi for VS Code workspace. 4.2 is the only one with a circuit (Uno, engine-sim chip, potentiometer, logic analyzer). 4.3 and 4.4 use the ESP32 as a small C computer: the program runs once in setup() and prints to the Serial Monitor.")

slide("twosteps", head("From analog to digital", "Two separate steps: sample the time, round the value") + f'''
<div class="cols" style="align-items:center">
<div class="figure" style="width:1000px;height:480px">
<div style="position:absolute;left:20px;top:20px">{fig_twosteps()}</div>
{lbl("x(t), continuous", 40, 22, "t")}
{lbl("x[n] = x(nT<sub>s</sub>)", 700, 22, "o", 280)}
</div>
<div class="col">
<div class="step"><p class="badge">1</p><p><b>Sampling</b> discretises time: one value every T<sub>s</sub> = 1/f<sub>s</sub>. Lossless if the theorem holds.</p></div>
<div class="step"><p class="badge">2</p><p><b>Quantisation</b> discretises amplitude: 2<sup>N</sup> levels, step Δ. Always loses something.</p></div>
<p class="small">Both steps happen inside the ADC; their errors are independent and are budgeted separately.</p>
</div></div>''',
"Teal: the continuous sensor voltage. Orange stems: the samples, still with exact values. Dark bars: what the ADC actually stores, the nearest level. Point out that the two steps have very different characters: sampling is reversible (under the sampling theorem), quantisation is not. Errors in WHEN we sample (jitter) and in WHAT we store (quantisation) add up later in 4.3.")

slide("theorem", head("Sampling theorem", "A band-limited signal is fully described by its samples if f<sub>s</sub> &gt; 2 f<sub>max</sub>") + '''
<div class="cols">
<div class="col">
<p class="formula big">f<sub>s</sub> &gt; 2 f<sub>max</sub></p><p class="formula">⇔ &#160;f<sub>max</sub> &lt; f<sub>N</sub> = f<sub>s</sub>/2</p>
<p>The Nyquist frequency f<sub>N</sub> is the highest frequency the sampled sequence can represent unambiguously.</p>
<p class="small">Reconstruction: an ideal low-pass with cut-off f<sub>N</sub> (sinc interpolation) recovers x(t) exactly from x[n].</p>
</div>
<div class="col">
<div class="card"><p class="tag">Engine examples</p>
<p class="small">Knock sensor: resonances at 6.5 kHz and 10.5 kHz → ECUs sample at 20 – 50 kHz.</p>
<p class="small">Lambda probe: changes within tens of ms → 100 Hz is plenty.</p>
<p class="small">Crank speed: one value per tooth → the sampling is set by the engine, not by a clock.</p></div>
</div></div>''',
"The condition is strict inequality: a sine at exactly fs/2 can be sampled at its zero crossings and vanish. In practice you need a margin because real anti-aliasing filters are not brick walls (next slides). The engine examples show that the 'right' fs depends entirely on the signal; the last one foreshadows Exercise 4.4, where the samples are tied to crank angle instead of time.")

slide("digfreq", head("Analog vs digital frequency", "Only the ratio f / f<sub>s</sub> survives sampling") + f'''
<div class="figure" style="width:1664px;height:380px">
<div style="position:absolute;left:32px;top:20px">{fig_axes()}</div>
{lbl("analog frequency f [Hz]", 190, 36, "m", 420)}
{lbl("0", 104, 100, "", 60)}{lbl("f<sub>s</sub>/4", 444, 100, "", 120)}{lbl("f<sub>s</sub>/2", 804, 100, "o", 120)}{lbl("3f<sub>s</sub>/4", 1164, 100, "", 120)}{lbl("f<sub>s</sub>", 1524, 100, "", 80)}
{lbl("normalised f / f<sub>s</sub> [cycles/sample]", 190, 156, "m", 560)}{lbl("digital Ω = 2π f / f<sub>s</sub> [rad/sample]", 190, 276, "m", 560)}
{lbl("0", 104, 220, "", 60)}{lbl("0.25", 444, 220, "", 120)}{lbl("0.5", 804, 220, "o", 120)}{lbl("0.75", 1164, 220, "", 120)}{lbl("1", 1524, 220, "", 80)}
{lbl("0", 104, 340, "", 60)}{lbl("π/2", 444, 340, "", 120)}{lbl("π", 804, 340, "o", 120)}{lbl("3π/2", 1164, 340, "", 120)}{lbl("2π", 1524, 340, "", 80)}
</div>
<div class="cols">
<p class="formula" style="flex:1">x[n] = A cos(2π f n T<sub>s</sub> + φ) = A cos(Ω n + φ), &#160;Ω = 2π f / f<sub>s</sub></p>
<p class="small" style="flex:1">Rows: hertz · cycles per sample · radians per sample. The shaded half (0 … f<sub>s</sub>/2, Ω &lt; π) is all a real sampled signal can show; Ω and Ω + 2π give identical samples.</p>
</div>''',
"Key idea for the interactive page: the program only ever sees n, never seconds. A 1 kHz tone at 10 kHz and a 5 kHz tone at 50 kHz produce the same sequence (Ω = 0.2π). Frequency in a DSP program is therefore 'cycles per sample' or 'radians per sample'. Because cos(Ω n) = cos((Ω+2π) n) for integer n, the digital frequency axis is periodic with 2π – that periodicity IS aliasing.")

slide("aliasing", head("Aliasing", "Too fast a signal does not vanish – it reappears at a wrong, low frequency") + f'''
<div class="cols" style="align-items:flex-start">
<div class="figure" style="width:1000px;height:460px">
<div style="position:absolute;left:0px;top:20px">{fig_alias()}</div>
{lbl("true: 0.9 f<sub>s</sub>", 40, 14, "t", 300)}
{lbl("seen: 0.1 f<sub>s</sub>", 700, 14, "o", 280)}
</div>
<div class="col">
<div class="figure" style="width:600px;height:460px">
<div style="position:absolute;left:0;top:20px">{fig_fold()}</div>
{lbl("f<sub>alias</sub>", 64, 20, "o", 120)}
{lbl("f<sub>s</sub>/2", 166, 410, "", 90)}{lbl("f<sub>s</sub>", 312, 410, "", 60)}{lbl("2f<sub>s</sub>", 548, 410, "", 60)}
</div></div></div>
<p class="formula">f<sub>alias</sub> = | f − k·f<sub>s</sub> |, &#160;k chosen so that the result lies in [0, f<sub>s</sub>/2]</p>''',
"Left: 12 samples of a tone at 0.9 fs. Each sample advances the phase by 0.9 cycles = −0.1 cycles, so the dots trace a slow cosine at 0.1 fs. Nothing in the sampled data tells the two apart. Right: the folding diagram (apparent vs true frequency) – a triangle wave with corners at multiples of fs/2. Ask students: where does a 10.5 kHz knock mode land at fs = 16 kHz? (5.5 kHz.) Sheet 5 measures this on the ESP32.")

slide("antialias", head("Anti-aliasing filter", "Remove what cannot be represented – before the ADC") + f'''
<div class="cols" style="align-items:flex-start">
<div class="figure" style="width:1100px;height:460px">
<div style="position:absolute;left:0;top:20px">{fig_aaf()}</div>
{lbl("wanted band", 70, 210, "t", 200)}
{lbl("analog low-pass |H(f)|", 300, 40, "o", 340)}
{lbl("disturbance", 740, 170, "", 200)}
{lbl("its alias", 250, 160, "o", 160)}
{lbl("f<sub>s</sub>/2", 455, 410, "", 90)}{lbl("f<sub>s</sub>", 880, 410, "", 60)}
</div>
<div class="col">
<p>After sampling, an alias sits <b>inside</b> the wanted band: no digital filter can separate it any more.</p>
<p class="small">Real filters need a transition band, so f<sub>s</sub> is chosen 2.5 – 5 × f<sub>max</sub>, or higher with a cheap filter and digital decimation.</p>
</div></div>''',
"The order matters: filter in the analog domain, then sample. Once the disturbance has folded to 0.25 fs, it is indistinguishable from a real 0.25 fs component. The interactive page lets you put an RC or higher-order low-pass in front of the sampler and watch the alias shrink. Mention that oversampling + digital decimation filter is the modern trick (cheap analog filter, sharp digital filter).")

slide("demo", '''<div class="head"><p class="eyebrow">Interactive</p><h2>Try it: the sampling explorer</h2>
<p class="lead">Two tones, adjustable f<sub>s</sub>, an anti-aliasing filter and the spectrum before and after sampling – all live in the browser.</p></div>
<div class="cols">
<div class="card"><p class="tag">Explore</p><p class="small">Move one tone across f<sub>s</sub>/2 and watch its digital frequency fold back.</p></div>
<div class="card"><p class="tag">Mix</p><p class="small">Low tone + high tone: the aliased high tone lands next to the low one.</p></div>
<div class="card"><p class="tag">Filter</p><p class="small">Switch on the low-pass and change its order and cut-off.</p></div>
</div>
<p class="lead">Link: <a href="https://claude.ai/artifact/FJiyMxxdDxBYvA3VmbRJsC">Sampling explorer (interactive page)</a></p>''',
"Open the interactive page now. Suggested sequence: (1) a single tone at 1 kHz with fs = 10 kHz; raise it slowly to 9 kHz and read the digital frequency. (2) Preset 'knock + valve': the 10.5 kHz mode aliases into the band. (3) Switch on the filter: first order hardly helps, fourth order does. (4) Quantisation slider: what 4 bits look like.",
cls="statement")

slide("sar", head("ADC hardware", "Both boards use a successive-approximation (SAR) converter") + f'''
<div class="cols" style="align-items:flex-start">
<div class="figure" style="width:900px;height:460px">
<div style="position:absolute;left:0;top:20px">{fig_sar()}</div>
{lbl("V<sub>in</sub> (held)", 700, 220, "t", 200)}
{lbl("DAC trial value, one bit per clock", 60, 420, "o", 600)}
</div>
<div class="col">
<div class="step"><p class="badge">1</p><p class="small"><b>Sample &amp; hold:</b> a capacitor is charged to V<sub>in</sub>, then disconnected – the sampling instant.</p></div>
<div class="step"><p class="badge">2</p><p class="small"><b>Binary search:</b> try MSB, compare, keep or drop; then the next bit. N bits = N comparisons.</p></div>
<div class="step"><p class="badge">3</p><p class="small"><b>Result:</b> code = ⌊V<sub>in</sub> · 2<sup>N</sup> / V<sub>ref</sub>⌋, LSB Δ = V<sub>ref</sub> / 2<sup>N</sup>.</p></div>
</div></div>''',
"Dots: orange = bit kept (trial below Vin), dark = bit dropped. The hold capacitor is why the conversion time does not blur the sample: the input is frozen during the binary search. Consequences: the sampling instant is the start of the conversion (jitter there matters), the conversion time sets the maximum rate, and a high source impedance cannot charge the capacitor in time (Uno: keep it below 10 kΩ).")

slide("uno", head("Arduino Uno · ATmega328P", "One 10-bit ADC, multiplexed over A0 … A5") + '''
<div class="cols">
<div class="col">
<table>
<tr><th style="width:44%">Property</th><th>Value</th></tr>
<tr><td>Resolution</td><td>10 bit, codes 0 … 1023</td></tr>
<tr><td>Reference</td><td>AVcc = 5 V (default), 1.1 V internal, AREF</td></tr>
<tr><td>ADC clock</td><td>16 MHz / 128 = 125 kHz (50 – 200 kHz for 10 bit)</td></tr>
<tr><td>Conversion</td><td>13 ADC clocks ≈ 104 µs (first: 25)</td></tr>
<tr><td>analogRead()</td><td>≈ 112 µs incl. overhead → &lt; 9 kHz</td></tr>
<tr><td>Channels</td><td>6 inputs, one converter</td></tr>
</table>
</div>
<div class="col" style="flex:0.6">
<div class="card"><p class="tag">Consequences</p>
<p class="small">Two channels cannot be sampled at the same instant.</p>
<p class="small">At 5 kHz one conversion takes half of every sampling period.</p>
<p class="small">Wokwi simulates the AVR cycle by cycle: timings are realistic.</p></div>
</div></div>''',
"LSB for 4.1b: 5 V/1024 = 4.88 mV (do not show before the exercise is due). The 13-cycle conversion at 125 kHz is 104 µs – that is exactly the pulse width the students will measure on D1 in 4.2b, plus ISR overhead. A faster ADC clock (prescaler 16 or 32) works with reduced accuracy; Sheet 5 uses that. In 4.2 the pot (A0) is read only between blocks because there is only one converter.")

slide("esp32", head("ESP32 · two SAR ADCs", "12 bit, but with attenuation, a nonlinear curve and Wi-Fi caveats") + '''
<div class="cols">
<div class="col">
<table>
<tr><th style="width:40%">Property</th><th>Value</th></tr>
<tr><td>Resolution</td><td>12 bit, codes 0 … 4095</td></tr>
<tr><td>Converters</td><td>ADC1: 8 ch (GPIO 32 – 39) · ADC2: 10 ch</td></tr>
<tr><td>Input range</td><td>set by attenuation 0 / 2.5 / 6 / 11 dB; Arduino default 11 dB ≈ 0 … 3.1 V</td></tr>
<tr><td>Accuracy</td><td>reference 1.0 – 1.2 V per chip, curve bends near the ends</td></tr>
<tr><td>Speed</td><td>analogRead() tens of µs; continuous DMA mode for fixed high rates</td></tr>
</table>
</div>
<div class="col" style="flex:0.6">
<div class="card"><p class="tag">Practice</p>
<p class="small">Use ADC1 – ADC2 is blocked while Wi-Fi runs.</p>
<p class="small">analogReadMilliVolts() applies the factory calibration.</p>
<p class="small">Wokwi models an ideal linear 0 … 3.3 V ADC – Sheet 4 uses that idealisation.</p></div>
</div></div>''',
"Real ESP32 ADCs are known for poor linearity and noise: about 9 – 10 effective bits in practice, despite 12 nominal bits. Mention the input-only pins GPIO 34 – 39 (good for analog inputs, pin names esp:D34 in the Wokwi diagram). The sheet uses 3.3 V / 4096 for the LSB (4.1b: 0.806 mV) – that is the idealised Wokwi converter.")

slide("compare", head("Side by side", "More bits do not automatically mean a better measurement") + '''
<table>
<tr><th style="width:28%"> </th><th style="width:36%">Arduino Uno</th><th>ESP32</th></tr>
<tr><td>Bits / codes</td><td>10 / 1024</td><td>12 / 4096</td></tr>
<tr><td>Full scale (as on the sheet)</td><td>0 … 5 V</td><td>0 … 3.3 V</td></tr>
<tr><td>1 LSB = V<sub>FS</sub> / 2<sup>N</sup></td><td>Ex. 4.1 b</td><td>Ex. 4.1 b</td></tr>
<tr><td>Quantisation SNR, full-scale sine</td><td>≈ 62 dB</td><td>≈ 74 dB</td></tr>
<tr><td>CPU / floating point</td><td>8 bit, 16 MHz, no FPU, 2 KB RAM</td><td>32 bit, 240 MHz, float FPU, ≈ 300 KB RAM</td></tr>
<tr><td>Used on Sheet 4 for</td><td>4.2 real-time sampling</td><td>4.3, 4.4 as a C computer</td></tr>
</table>
<p class="small">Whether the extra bits help depends on what else limits the measurement: sensor noise, jitter, unused input range (4.2 c, 4.3 d).</p>''',
"The SNR numbers come straight from 6.02 N + 1.76 dB, which is on the next slide. The punchline of 4.2c is that sensor noise of a few mV swamps the quantisation noise of the Uno, so the ESP32 would not help there. The punchline of 4.3d is that jitter can destroy far more bits than the ADC has.")

slide("qnoise", head("Quantisation noise", "If the signal is busy, the rounding error behaves like white noise") + '''
<div class="cols">
<div class="col">
<p class="formula">e = x<sub>q</sub> − x ~ U[−Δ/2, Δ/2) &#160;⇒&#160; σ<sub>e</sub><sup>2</sup> = Δ<sup>2</sup>/12</p>
<p class="formula big">SNR ≈ 6.02 N + 1.76 dB</p>
<p class="small">for a full-scale sine; every factor 10 below full scale costs 20 dB.</p>
</div>
<div class="col">
<div class="card"><p class="tag">When the model holds</p>
<p class="small">The signal crosses many levels between samples and is not locked to f<sub>s</sub>.</p></div>
<div class="card"><p class="tag">When it fails</p>
<p class="small">Constant or slow input, very few bits, f<sub>0</sub>/f<sub>s</sub> a simple fraction: the error becomes deterministic distortion.</p></div>
</div></div>''',
"The derivation of the 6.02 N + 1.76 rule is Exercise 4.1a – do it on the board or leave it to the students. The failure cases are tested: 4.2d (pot at a constant voltage – same code every time), 4.3a (N = 4, 5: formula off by about 1 dB). That is why 4.3 uses f0 = 1234.5 Hz, not commensurate with fs = 50 kHz.")

slide("procgain", head("Processing gain", "White noise spreads over 0 … f<sub>s</sub>/2 – a narrow filter keeps only a slice") + '''
<div class="cols" style="align-items:center">
<div class="col">
<p class="formula big">ΔSNR = 10 log<sub>10</sub>( f<sub>s</sub> / 2B )</p>
<p>Oversampling plus filtering trades sample rate for resolution: each doubling of f<sub>s</sub> gives 3 dB, i.e. half a bit.</p>
</div>
<div class="col" style="flex:0.7">
<div class="card"><p class="tag">Knock detector, Ex. 4.1 d</p>
<p class="small">The detector only looks at a band B around the knock frequency. How many bits does that save at f<sub>s</sub> = 50 kHz, B = 1 kHz?</p></div>
</div></div>''',
"Assumption: the quantisation noise is white, so its power density is flat over 0 … fs/2. A band-pass of width B keeps the fraction 2B/fs. This is also the principle behind sigma-delta converters (noise shaping pushes the noise further out of band). Answer for 4.1d is in the solution: 14 dB, about 2.3 bits.")

slide("jitter", head("Sampling jitter", "A wrong instant turns the slope of the signal into an amplitude error") + '''
<div class="cols">
<div class="col">
<p class="formula">t<sub>n</sub> = nT<sub>s</sub> + δ<sub>n</sub>, &#160;std(δ<sub>n</sub>) = σ<sub>j</sub></p>
<p class="formula">e<sub>n</sub> ≈ ẋ(nT<sub>s</sub>) · δ<sub>n</sub></p>
<p class="formula big">SNR<sub>j</sub> = −20 log<sub>10</sub>(2π f σ<sub>j</sub>)</p>
</div>
<div class="col">
<div class="card"><p class="tag">Grows with frequency</p><p class="small">−20 dB per decade of f and per decade of σ<sub>j</sub>. Independent of the number of bits.</p></div>
<div class="card"><p class="tag">Sources</p><p class="small">Polling micros() (4 µs steps on the Uno), other interrupts delaying the ISR, clock jitter.</p></div>
<p class="small">ENOB = (SNR − 1.76) / 6.02: the bits of an ideal ADC with the same SNR.</p>
</div></div>''',
"The derivation is 4.1e: for x = A sin ωt the slope has rms A ω/√2, so the error power is A²ω²σj²/2 and the signal power A²/2. Ask: which jitter keeps a 12-bit ADC intact at 6.5 kHz? (About 5 ns – only hardware triggering achieves that.)")

slide("jitterstat", '''<p class="eyebrow">The lesson of 4.1 e and 4.3 d</p>
<h2>For kHz signals, the sampling clock – not the ADC – decides how many bits you really get.</h2>
<p class="lead">A software loop that polls micros() makes a 10-bit converter perform like a few-bit converter at the knock frequency. Hence: timer interrupts, hardware-triggered conversions.</p>''',
"Let the students compute the exact number themselves in 4.1e (ii) and confirm it with the program in 4.3d. This slide motivates everything that follows in the programming part: why we use a hardware timer and an ISR instead of a loop.",
cls="statement")

slide("record", head("Programming concept 1", "Record first, print afterwards") + '''
<div class="cols">
<div class="col">
<p>5000 samples/s × ~11 characters per CSV line ≈ 55&#160;000 characters/s.</p>
<p>The UART at 115&#160;200 baud carries 11&#160;520 characters/s.</p>
<p class="small">So 4.2 records a block of 400 samples into RAM (800 bytes of the Uno’s 2 KB), stops the timer, and prints at leisure.</p>
</div>
<div class="col">
<p class="code"><span class="c">// loop(): one block per call</span><br>number_of_samples_recorded = 0;<br>block_complete = false;<br>start_timer1_sampling_clock(); <span class="c">// ISR fills the buffer</span><br><span class="k">while</span> (!block_complete) { } &#160;<span class="c">// CPU just waits</span><br><span class="c">// timer stopped: print 400 lines</span><br><span class="k">for</span> (sample_index = 0;<br>&#160;&#160;&#160;&#160;&#160;sample_index &lt; SAMPLES_PER_BLOCK; sample_index++) …</p>
</div></div>''',
"A classic pattern for fast signals on small microcontrollers: the real-time part (sampling) must never wait for the slow part (communication). 10 bits per character at 115200 baud (start + 8 data + stop). The TDC flag is packed into bit 15 of each sample because a 10-bit code leaves 6 bits free – no second array needed.")

slide("timer", head("Programming concept 2", "Timer1 in CTC mode is the sampling clock") + f'''
<div class="cols" style="align-items:flex-start">
<div class="figure" style="width:1100px;height:420px">
<div style="position:absolute;left:0;top:10px">{fig_timer()}</div>
{lbl("OCR1A", 960, 14, "o", 140)}
{lbl("TCNT1", 50, 70, "", 140)}
{lbl("compare match → ISR, TCNT1 = 0", 300, 370, "t", 600)}
</div>
<div class="col">
<p class="formula">f<sub>s</sub> = F<sub>CPU</sub> / ( prescaler · (OCR1A + 1) )</p>
<p class="small">TCCR1B: WGM12 = CTC, CS11 = prescaler 8 (writing it starts the timer). TIMSK1: OCIE1A enables the interrupt.</p>
<p class="small">Hardware fixes the instants – the CPU load does not.</p>
</div></div>''',
"CTC = clear timer on compare match. The counter counts 0 … OCR1A, that is OCR1A+1 ticks per period – the classic off-by-one. Compute OCR1A for 5 kHz together only after 4.2a is due. The 16-bit register limits the slowest rate per prescaler; the students find that limit in 4.2a. Timer1 normally drives PWM on pins 9/10; here it belongs to sampling.")

slide("isr", head("Programming concept 3", "ISRs: short, volatile and flag-based") + '''
<div class="cols">
<div class="col">
<p class="code"><span class="k">volatile</span> uint16_t<br>&#160;&#160;adc_samples_with_tdc_flag[SAMPLES_PER_BLOCK];<br><span class="k">volatile</span> bool block_complete;<br><span class="k">volatile</span> uint8_t tdc_pulse_since_last_sample;<br><br><span class="k">void</span> remember_tdc_pulse() {<br>&#160;&#160;tdc_pulse_since_last_sample = 1; }<br><span class="c">// INT0: only set a flag</span><br><br>ISR(TIMER1_COMPA_vect) {<br>&#160;&#160;<span class="c">// debug pin, one sample, flag</span><br>}</p>
</div>
<div class="col">
<div class="step"><p class="badge">1</p><p class="small"><b>volatile</b>: the variable changes outside the normal flow – the compiler must re-read it from RAM every time.</p></div>
<div class="step"><p class="badge">2</p><p class="small"><b>Short</b>: while one ISR runs, others wait – their delay is jitter. No Serial, no delay().</p></div>
<div class="step"><p class="badge">3</p><p class="small"><b>Flags</b>: the TDC interrupt only marks the event; the sample ISR attaches it to the next sample.</p></div>
<div class="step"><p class="badge">4</p><p class="small"><b>Atomicity</b>: the AVR reads 16-bit values in two steps – share them only with interrupts off or via 8-bit flags.</p></div>
</div></div>''',
"Without volatile, while(!block_complete){} can be compiled into an endless loop, because the compiler sees no write to block_complete inside the loop. analogRead() inside the ISR is a trade-off: it blocks for ~104 µs. The cleaner alternative is ADC auto-trigger from a timer (conversion started by hardware, ADC-complete interrupt collects the result) – zero software jitter. The TDC position thus has a resolution of one sampling period (3.6° at 3000 rpm).")

slide("analyzer", head("Programming concept 4", "Debug pins: an oscilloscope for your code") + f'''
<div class="figure" style="width:1100px;height:370px">
<div style="position:absolute;left:0;top:20px">{fig_logic()}</div>
{lbl("D0 · pin 8 toggles per sample", 50, 136, "o", 600)}
{lbl("D1 · pin 9 high during the ISR", 340, 290, "t", 600)}
</div>
<div class="cols">
<p class="code" style="flex:1">PORTB |= _BV(PB1); &#160;<span class="c">// pin 9 HIGH</span><br>PINB = _BV(PB0); &#160;&#160;&#160;<span class="c">// toggle pin 8</span><br><span class="c">// … sample …</span><br>PORTB &amp;= ~_BV(PB1); <span class="c">// pin 9 LOW</span></p>
<p class="small" style="flex:1">Direct port access: 2 CPU cycles instead of ~4 µs for digitalWrite(), so the probe does not distort the measurement. Wokwi saves the traces as wokwi.vcd.</p>
</div>''',
"Wokwi writes a VCD file (wokwi.vcd) that opens in PulseView or GTKWave. D0 period = 2 × sampling period, D1 pulse width = ISR duration. Writing a 1 into PINx toggles the pin – an AVR peculiarity. The order inside the ISR matters: pin 9 HIGH as the first, LOW as the last statement, so the pulse covers everything.")

slide("esp32c", head("Programming concept 5", "The ESP32 as a small C computer (4.3, 4.4)") + '''
<div style="display:grid;grid-template-columns:repeat(2,1fr);gap:32px">
<div class="card"><p class="tag">Run once</p><p class="small">Everything happens in setup(); printf goes to the Serial Monitor; loop() stays empty. The last line is “done.”</p></div>
<div class="card"><p class="tag">Heap, not static</p><p class="small">Static arrays share a small segment (≈ 75 KB usable): long arrays come from malloc() – and are checked for NULL.</p></div>
<div class="card"><p class="tag">float vs double</p><p class="small">The FPU handles float only; double runs in software. Store samples as float or int16, sum in double.</p></div>
<div class="card"><p class="tag">Reproducible noise</p><p class="small">A fixed-seed xorshift generator plus Box–Muller gives the same Gaussian jitter on every run and every machine.</p></div>
</div>''',
"These are the C idioms the students meet in sheet04_quant and sheet04_angle. A float running sum over 10^4 terms loses precision, so all sums are double. int16 with 0.1 mV per LSB halves the memory of the 25 000 ion-current samples in 4.4. Box–Muller: two uniform numbers u1, u2 give sqrt(−2 ln u1)·cos(2π u2) ~ N(0,1); urand never returns 0, so log is safe.")

slide("measure", head("Programming concept 6", "Measure an imperfection by comparing with the ideal") + '''
<div class="cols">
<div class="col">
<div class="step"><p class="badge">x</p><p class="small">Ideal samples: the sine at the exact instants, unrounded – the reference.</p></div>
<div class="step"><p class="badge">y</p><p class="small">The same samples after the imperfection: quantiser (4.3 a, b), jittered instant (c), or both (d).</p></div>
<div class="step"><p class="badge">e</p><p class="small">Error y − x; the SNR is the power ratio.</p></div>
</div>
<div class="col">
<p class="formula">SNR = 10 log<sub>10</sub> ( Σ x<sup>2</sup> / Σ (y − x)<sup>2</sup> )</p>
<p class="small">Mid-tread quantiser: 0 is an output level, codes −2<sup>N−1</sup> … 2<sup>N−1</sup>−1, clipping at the ends, the value returned in the same units as x.</p>
</div></div>''',
"This 'reference minus distorted' pattern is general: it works for any impairment the simulation can switch on and off. The program prints the measured SNR next to the formula, so the students immediately see where the model holds. Do not show the quantiser code – it is the TODO of 4.3a.")

slide("angle", head("Time domain vs crank-angle domain", "The crank wheel tells us the angle – the cam tells us which revolution") + f'''
<div class="figure" style="width:1664px;height:330px">
<div style="position:absolute;left:32px;top:16px">{fig_crank()}</div>
{lbl("crank 60-2: one rising edge every 6°", 40, 170, "", 600)}
{lbl("gap: 18°", 770, 0, "o", 200)}
{lbl("tooth 0", 990, 0, "o", 160)}
{lbl("cam: tells 0° from 360°", 40, 284, "t", 500)}
</div>
<div class="cols">
<div class="step" style="flex:1"><p class="badge">a</p><p class="small">Gap: edge interval &gt; 2 × previous one. Then +6° per edge, +18° across the gap, unwrapped.</p></div>
<div class="step" style="flex:1"><p class="badge">b</p><p class="small">Angle grid: θ → time between two edges, then time → value between two samples.</p></div>
<div class="step" style="flex:1"><p class="badge">c</p><p class="small">Compare cycles: correlation in the time domain vs in the angle domain.</p></div>
</div>''',
"The crank turns twice per 720° engine cycle; the crank wheel alone cannot tell the two revolutions apart, the cam (one turn per cycle) can. The ratio test (> 2× the previous interval, nominally 3×) works at every speed, unlike a fixed time threshold. Angles are 'unwrapped' (kept growing past 720°) so that interpolation never crosses a jump. Edge time stamps come from an input-capture timer with 2 µs resolution – students change that to 20 µs in 4.4b and explain the difference.")

slide("angledomain", head("Which domain makes the signal stationary?", "Crank-synchronous events live in angle, resonances live in time") + '''
<div class="cols">
<div class="card"><p class="tag">Angle-based</p><h3>Fixed Δθ per sample</h3><p class="small">Ion current, cylinder pressure, tooth time, misfire: the shape repeats every 720°, at any speed.</p></div>
<div class="card"><p class="tag">Time-based</p><h3>Fixed T<sub>s</sub> per sample</h3><p class="small">Knock resonances, valve impacts: fixed frequency and decay time, independent of speed.</p></div>
</div>
<p class="lead">Sampling in angle means f<sub>s,eq</sub> = ω / Δθ changes with speed. What does that do to the sampling theorem for a 10.5 kHz knock mode at idle and at 6000 rpm? (Ex. 4.4 e)</p>''',
"The question at the bottom ties the whole sheet together: the sampling theorem applies to the equivalent time-domain rate, which in angle sampling scales with engine speed. Let the students work out the numbers in 4.4e. The common ECU solution: sample knock in time, evaluate it in an angle window.")

slide("summary", head("Take-aways", "What to remember from Sheet 4") + '''
<div style="display:grid;grid-template-columns:repeat(2,1fr);gap:32px">
<div class="card"><p class="tag">Sampling</p><p class="small">f<sub>s</sub> &gt; 2 f<sub>max</sub>; above f<sub>s</sub>/2 a tone folds back. Filter in analog, before the ADC.</p></div>
<div class="card"><p class="tag">Quantisation</p><p class="small">Δ²/12, 6.02 N + 1.76 dB – valid for busy signals; unused range costs 20 dB per decade.</p></div>
<div class="card"><p class="tag">Jitter</p><p class="small">−20 log(2π f σ<sub>j</sub>): for kHz signals the clock matters more than the bits.</p></div>
<div class="card"><p class="tag">Code</p><p class="small">Timer + ISR for the instants, volatile flags, record-then-print, debug pins; heap and double sums on the ESP32.</p></div>
</div>
<p class="small">Deliverables: 4.1 derivations · 4.2 sketch, analyzer screenshot, quiet-window results · 4.3 SNR tables · 4.4 program, angle errors, correlation table and plots.</p>''',
"Wrap-up. Next sheet (5): aliasing measured on the real converters of the Uno and the ESP32, anti-aliasing filters and reconstruction.",
cls="dark")
print("ok")
