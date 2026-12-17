"""Plots for the Butterworth deck (run: python3 -I plots.py <outdir>)."""
import sys, math
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

out = sys.argv[1]
INK = "#1B1F24"; RED = "#D7263D"; STEEL = "#4A6274"; GREY = "#9AA5AE"
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 13,
                     "axes.edgecolor": INK, "axes.labelcolor": INK,
                     "xtick.color": INK, "ytick.color": INK})
fc = 12e3

# 1) magnitude of Butterworth orders 1, 2, 4
f = np.logspace(np.log10(500), np.log10(100e3), 600)
fig, ax = plt.subplots(figsize=(6.4, 4.2), dpi=200)
for n, col, lw in ((1, GREY, 2), (2, RED, 3.2), (4, STEEL, 2)):
    ax.semilogx(f / 1e3, -10 * np.log10(1 + (f / fc) ** (2 * n)), color=col, lw=lw,
                label={1: "n = 1 (RC)", 2: "n = 2", 4: "n = 4"}[n])
for fk, lab in ((6.5, "6.5 kHz"), (10.5, "10.5 kHz")):
    ax.axvline(fk, color=INK, lw=0.8, ls=":")
    ax.text(fk * 0.97, -46, lab, rotation=90, ha="right", va="bottom", fontsize=11, color=INK)
ax.axhline(-3.01, color=INK, lw=0.8, ls="--")
ax.text(0.55, -4.2, "-3 dB at fc = 12 kHz", fontsize=11, color=INK, va="top")
ax.set_xlim(0.5, 100); ax.set_ylim(-50, 3)
ax.set_xlabel("frequency [kHz]"); ax.set_ylabel("|H(f)| [dB]")
ax.grid(True, which="both", color="#E3E7EA", lw=0.6)
ax.legend(loc="lower left", frameon=False)
for s in ("top", "right"): ax.spines[s].set_visible(False)
fig.tight_layout(); fig.savefig(f"{out}/magnitude.png"); plt.close(fig)

# 2) step response: exact discretisation vs explicit Euler, dt = 1 us
w0 = 2 * math.pi * fc; Q = 1 / math.sqrt(2); dt = 1e-6
def rk4_over(p, v, x, h_total, sub=100):
    h = h_total / sub
    for _ in range(sub):
        f1 = lambda p, v: (v, w0 * w0 * (x - p) - w0 / Q * v)
        k1 = f1(p, v); k2 = f1(p + h/2*k1[0], v + h/2*k1[1])
        k3 = f1(p + h/2*k2[0], v + h/2*k2[1]); k4 = f1(p + h*k3[0], v + h*k3[1])
        p += h/6*(k1[0]+2*k2[0]+2*k3[0]+k4[0]); v += h/6*(k1[1]+2*k2[1]+2*k3[1]+k4[1])
    return p, v
a11, a21 = rk4_over(1, 0, 0, dt); a12, a22 = rk4_over(0, 1, 0, dt); b1, b2 = rk4_over(0, 0, 1, dt)
N = 250; t = np.arange(N + 1)
yex = [0.0]; p = v = 0.0
for n in range(N):
    p, v = a11*p + a12*v + b1, a21*p + a22*v + b2; yex.append(p)
yeu = [0.0]; p = v = 0.0
for n in range(N):
    p, v = p + dt*v, v + dt*(w0*w0*(1-p) - w0/Q*v); yeu.append(p)
fig, ax = plt.subplots(figsize=(6.4, 4.2), dpi=200)
ax.axhline(1, color=INK, lw=0.8, ls="--")
ax.plot(t, yeu, color=GREY, lw=2, label="explicit Euler (5.1 % overshoot)")
ax.plot(t, yex, color=RED, lw=3, label="exact step A, B (4.3 % overshoot)")
i = int(np.argmax(yex)); ax.plot(i, yex[i], "o", color=RED)
ax.annotate(f"{(yex[i]-1)*100:.2f} % at {i} us", (i, yex[i]), (i + 30, 0.78),
            arrowprops=dict(arrowstyle="->", color=INK), fontsize=12, color=INK)
ax.set_xlim(0, N); ax.set_ylim(0, 1.15)
ax.set_xlabel("time [us]  (one step = 1 us)"); ax.set_ylabel("output y for a unit step")
ax.grid(True, color="#E3E7EA", lw=0.6); ax.legend(loc="lower right", frameon=False)
for s in ("top", "right"): ax.spines[s].set_visible(False)
fig.tight_layout(); fig.savefig(f"{out}/step.png"); plt.close(fig)
print("overshoot", (max(yex)-1)*100, "euler", (max(yeu)-1)*100)
