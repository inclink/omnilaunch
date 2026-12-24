# Prisma HOME's own sounds for what goes from one Switch to another, made here
# by synthesis (nothing recorded, nothing of anyone else's): they can be
# published.   python3 tools/make_transfer_sounds.py   (needs numpy, scipy)
import os, wave
import numpy as np
from scipy.signal import butter, sosfilt

R = 44100
OUT = os.path.join(os.path.dirname(__file__), '..', 'romfs', 'sounds', 'prisma')
rng = np.random.default_rng(11)

def buf(d): return np.zeros((int(R * d), 2))
def put(b, x, t, g=1.0, pan=0.0):
    i = int(t * R); n = min(len(x), len(b) - i)
    b[i:i + n, 0] += g * x[:n] * np.sqrt(0.5 * (1 - pan)); b[i:i + n, 1] += g * x[:n] * np.sqrt(0.5 * (1 + pan))
def band(x, lo, hi): return sosfilt(butter(2, [lo, hi], 'band', fs=R, output='sos'), x)

def bell(f, d=0.9, tau=0.28):  # a soft mallet: a round body and a little glass on top
    t = np.arange(int(R * d)) / R
    y = sum(a * np.sin(2 * np.pi * f * m * t) * np.exp(-t / (tau * k)) for m, a, k in ((1, 1, 1), (2, .22, .6), (3.01, .10, .35), (5.4, .04, .15)))
    n = int(.004 * R); y[:n] *= np.linspace(0, 1, n); m = int(.05 * R); y[-m:] *= np.linspace(1, 0, m)
    return y
def air(d, f0, f1, shape):  # a breath that moves from one pitch to another
    n = int(R * d); x = rng.standard_normal(n); u = np.linspace(0, 1, n)
    y = band(x, f0 * .7, f0 * 1.4) * (1 - u) + band(x, f1 * .7, f1 * 1.4) * u
    y *= shape(u); return y / np.abs(y).max()
def room(b, wet=.16):  # a small space, so they do not sound dry
    out = b.copy()
    for d, g in ((.031, .5), (.047, .42), (.071, .33), (.103, .24), (.149, .16)):
        n = int(d * R); out[n:] += wet * g * b[:-n, ::-1]
    return out
def save(name, b, peak=-8.0):
    b = room(b); b = sosfilt(butter(2, 90, 'high', fs=R, output='sos'), b, axis=0)
    n = int(.03 * R); b[-n:] *= np.linspace(1, 0, n)[:, None] ** 2
    b = b / np.abs(b).max() * 10 ** (peak / 20)
    os.makedirs(OUT, exist_ok=True)
    with wave.open(os.path.join(OUT, name + '.wav'), 'wb') as w:
        w.setparams((2, 2, R, 0, 'NONE', '')); w.writeframes((b * 32767).round().astype('<i2').tobytes())
    print(name, round(len(b) / R, 2), 's')

swell = lambda u: np.sin(np.pi * u) ** 1.5
D5, E5, G5, A5, B5, D6, E6, G6 = 587.3, 659.3, 784.0, 880.0, 987.8, 1174.7, 1318.5, 1568.0
# Something wants to come in: two notes that ask.
b = buf(1.0); put(b, bell(G5), 0, .8, -.2); put(b, bell(D6), .13, .9, .2); save('transfer_ask', b, -9)
# It left and got there: air that rises and one note, light and short.
b = buf(1.0); put(b, air(.42, 700, 3200, swell), 0, .28, .1); put(b, bell(B5, .7, .2), .26, .7, .1); put(b, bell(E6, .6, .18), .34, .6, .25); save('transfer_sent', b, -10)
# It is here: a chord that opens, the warmest of them.
b = buf(1.7)
for i, (f, p) in enumerate(((D5, -.3), (G5, -.1), (B5, .1), (D6, .3))): put(b, bell(f, 1.3, .42), .085 * i, .75, p)
put(b, bell(G6, 1.0, .3), .40, .35, 0); save('transfer_here', b, -8)
# The ribbon: cloth that slides, a small pop, and sparkle.
b = buf(1.25); put(b, air(.26, 1500, 4200, lambda u: u ** .6 * (1 - u) ** .5), 0, .55, -.1)
t = np.arange(int(R * .09)) / R; put(b, np.sin(2 * np.pi * (420 * t - 1500 * t * t)) * np.exp(-t / .02), .24, .8)
for i, f in enumerate((A5, D6, E6, G6, 2093.0)): put(b, bell(f, .6, .16), .27 + .055 * i, .45 - .04 * i, -.4 + .2 * i)
save('gift_open', b, -8)
