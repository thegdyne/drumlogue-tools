"""Measures one drum hit closely: its attack, body and tail, its pitch and overtones. Numbers in, numbers out.

The sound is given as samples (n, 2) with the hit at sample `at`. Nothing here reads or writes a file.
"""
import numpy as np
from scipy.signal import butter, sosfilt, sosfiltfilt

BANDS = 24
LOWEST, HIGHEST = 30.0, 18000.0
EDGES = np.geomspace(LOWEST, HIGHEST, BANDS + 1)
WIDE = {"all": (None, None), "low": (None, 200), "mid": (200, 2000), "high": (2000, 8000), "air": (8000, None)}
PRE = 0.010      # kept before the hit
ATTACK, BODY = 0.050, 0.150
FLOOR = -90.0


def db(p):
    return 10 * np.log10(np.asarray(p, float) + 1e-12)


def filtered(x, rate, lo, hi):
    """One band, without moving it in time."""
    top = rate * 0.49
    if lo is None and hi is None:
        return x
    if lo is None:
        sos = butter(2, hi, "lowpass", fs=rate, output="sos")
    elif hi is None:
        sos = butter(2, lo, "highpass", fs=rate, output="sos")
    else:
        sos = butter(2, [lo, min(hi, top)], "bandpass", fs=rate, output="sos")
    return sosfiltfilt(sos, x)


def every(p, rate, step):
    """Mean power in each step of so many seconds."""
    n = int(round(step * rate))
    m = len(p) // n
    return p[:m * n].reshape(m, n).mean(1)


def envelope(x, rate, window):
    n = max(1, int(round(window * rate)))
    return np.convolve(x ** 2, np.ones(n) / n, mode="same")


CLOSE = np.concatenate([np.geomspace(LOWEST, 5000, 25), np.geomspace(5000, 20000, 11)[1:]])   # 10 above 5 kHz


def curves(sound, rate, step=0.0005):
    """Loudness every half millisecond in 34 bands, of the middle and of the sides: (2, bands, points) in dB."""
    out = []
    for part in ((sound[:, 0] + sound[:, 1]) / 2, (sound[:, 0] - sound[:, 1]) / 2):
        out.append([db(every(filtered(part, rate, lo, hi) ** 2, rate, step)) for lo, hi in zip(CLOSE, CLOSE[1:])])
    return np.array(out, "float16")


def onset(mono, rate, near, reach=0.02):
    """The sample where the hit near `near` starts: the last quiet point before its steepest rise."""
    a, z = max(0, near - int(reach * rate)), min(len(mono), near + int(reach * rate))
    pad = int(0.05 * rate)
    part = mono[max(0, a - pad):z + pad]
    env = np.sqrt(envelope(part, rate, 0.001))[a - max(0, a - pad):][:z - a]
    if not len(env) or env.max() <= 0:
        return near
    lag = max(1, int(0.002 * rate))
    rise = env[lag:] - env[:-lag]
    steep = int(np.argmax(rise)) + lag
    under = np.flatnonzero(env[:steep] < env[:steep + 1].min() + 0.1 * (env[steep] - env[:steep + 1].min()))
    return a + (int(under[-1]) if len(under) else 0)


def attack(mono, rate, at):
    """How sharp the hit is, in each wide band: the time from a tenth to seven tenths of its loudest few ms, when
    that loudest is, and how far the first 10 ms stand above what follows at 20 to 50 ms."""
    out = {}
    seg = mono[max(0, at - int(0.05 * rate)):at + int(0.3 * rate)]
    start = min(at, int(0.05 * rate))
    for name, (lo, hi) in WIDE.items():
        window = 0.006 if name == "low" else 0.002 if name == "mid" else 0.0006
        e = np.sqrt(envelope(filtered(seg, rate, lo, hi), rate, window))
        first = e[start - int(PRE * rate):start + int(ATTACK * rate)]
        steady = np.sqrt(envelope(first, rate, 0.005))  # one crackle of noise must not count as the top
        peak = int(np.argmax(steady))
        top = steady[peak]
        if top <= 1e-6:
            continue
        seven = int(np.argmax(first >= 0.7 * top))
        under = np.flatnonzero(first[:seven] < 0.1 * top)
        ten = int(under[-1]) if len(under) else 0
        before = np.sqrt(np.median(e[max(0, start - int(0.03 * rate)):max(1, start - int(0.008 * rate))] ** 2))
        later = np.sqrt(np.mean(e[start + int(0.02 * rate):start + int(ATTACK * rate)] ** 2))
        if top < 2 * before:                          # no more than what was already sounding: not this hit's
            continue
        out[name] = {"rise ms": round((seven - ten) / rate * 1000, 2),
                     "peak ms": round((peak - int(PRE * rate)) / rate * 1000, 2),
                     "level": round(float(20 * np.log10(top)), 1),
                     "stands out": round(float(20 * np.log10(first[:int((PRE + 0.01) * rate)].max() / (later + 1e-9))), 1)}
    return out


def decay(curve, step, top=None):
    """Seconds to fall 60 dB, read from a dB curve: the line through its peak down to `top` dB under it."""
    if len(curve) < 3:
        return None
    peak = int(np.argmax(curve))
    under = np.flatnonzero(curve[peak:] < curve[peak] - (top or 25))
    end = peak + (int(under[0]) if len(under) else len(curve) - peak)
    if end - peak < 3:
        return round(step * max(1, end - peak) * 60 / (top or 25), 3)
    slope = np.polyfit(np.arange(peak, end) * step, curve[peak:end], 1)[0]
    return round(float(-60 / slope), 3) if slope < -1 else None


def pitch(mono, rate, at, length):
    """The lowest tone's path: Hz near the start and where it settles, from the times it crosses zero."""
    seg = mono[at:at + int(min(length, 0.2) * rate)]
    low = filtered(np.concatenate([np.zeros(rate // 10), seg, np.zeros(rate // 10)]), rate, None, 400)[rate // 10:][:len(seg)]
    up = np.flatnonzero((low[:-1] < 0) & (low[1:] >= 0))
    if len(up) < 3:
        return None
    exact = up + low[up] / (low[up] - low[up + 1])
    hz = rate / np.diff(exact)
    loud = np.array([np.abs(low[int(a):int(b)]).max() for a, b in zip(exact, exact[1:])])
    hz = hz[loud > 0.1 * loud.max()]
    if len(hz) < 2:
        return None
    return {"start Hz": round(float(hz[0]), 1), "settles Hz": round(float(np.median(hz[len(hz) // 2:])), 1),
            "path Hz": [round(float(h), 1) for h in hz[:12]]}


def overtones(mono, rate, at, length, most=8):
    seg = mono[at + int(0.003 * rate):at + int(min(length, BODY) * rate)]
    if len(seg) < 512:
        return []
    size = 1 << 16
    spectrum = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), size))
    level = 20 * np.log10(spectrum + 1e-9)
    peaks = np.flatnonzero((level[1:-1] > level[:-2]) & (level[1:-1] >= level[2:])) + 1
    found, hz = [], rate / size
    for p in sorted(peaks, key=lambda p: -level[p]):
        f = p * hz
        if f < 30 or level[p] < level.max() - 36 or any(abs(f - g) < max(25, 0.06 * g) for g, _ in found):
            continue
        found.append((f, level[p] - level.max()))
        if len(found) == most:
            break
    return [{"Hz": round(float(f), 1), "dB": round(float(v), 1)} for f, v in sorted(found)]


def splash(x, rate, at, length):
    """How long the top rings, and whether that looks like a room: the fall slows down, and it spreads wider."""
    seg = x[max(0, at - int(PRE * rate)):at + int(length * rate)]
    mid, side = seg.mean(1), (seg[:, 0] - seg[:, 1]) / 2
    top = db(every(filtered(mid, rate, 2000, None) ** 2, rate, 0.005))
    peak = int(np.argmax(top))
    out = {"rings s": decay(top[peak:], 0.005, 40)}

    def slope(lo, hi):
        under = lambda d: np.flatnonzero(top[peak:] < top[peak] - d)
        a, z = under(lo), under(hi)
        if not len(a) or not len(z) or z[0] - a[0] < 4:
            return None
        t = np.arange(peak + a[0], peak + z[0])
        return float(np.polyfit(t * 0.005, top[t], 1)[0])

    early, late = slope(2, 14), slope(18, 36)
    out["early dB per s"] = None if early is None else round(early, 1)
    out["late dB per s"] = None if late is None else round(late, 1)

    def width(a, z):
        a, z = int((PRE + a) * rate), int((PRE + z) * rate)
        m, s = (filtered(mid, rate, 500, None)[a:z], filtered(side, rate, 500, None)[a:z])
        return None if len(m) < 100 or np.mean(m ** 2) < 1e-10 else float(db(np.mean(s ** 2)) - db(np.mean(m ** 2)))

    near, far = width(0, 0.05), width(min(length * 0.5, 0.15), min(length, 0.4))
    out["width early dB"] = None if near is None else round(near, 1)
    out["width late dB"] = None if far is None else round(far, 1)
    slows = early is not None and late is not None and early < 0 and late > early / 1.7
    widens = near is not None and far is not None and far - near > 4 and far > -15
    out["reverb"] = "likely" if slows and widens else "possible" if slows or widens else "no sign"
    return out


def measure(x, rate, at, length):
    """Everything about one hit. `length` is how long it has before the next one, in seconds."""
    x = np.asarray(x, float)
    if x.ndim == 1:
        x = np.stack([x, x], 1)
    mono = x.mean(1)
    a, z = at - int(PRE * rate), at + int(length * rate)
    pad = int(0.1 * rate)
    wide = mono[max(0, a - pad):z + pad]
    start = a - max(0, a - pad)
    first, body, tail, rings, fine = [], [], [], [], []
    for lo, hi in zip(EDGES, EDGES[1:]):
        p = filtered(wide, rate, lo, hi)[start:start + (z - a)] ** 2
        ms = every(p, rate, 0.001)
        cut = lambda s, e: round(float(db(p[int((PRE + s) * rate):int((PRE + e) * rate)].mean())), 1) \
            if int((PRE + s) * rate) < len(p) else FLOOR
        fine.append([round(float(v), 1) for v in db(ms[:int((PRE + ATTACK) * 1000)])])
        first.append(cut(0, ATTACK))
        body.append(cut(ATTACK, min(BODY, length)))
        tail.append(cut(BODY, length) if length > BODY + 0.02 else FLOOR)
        rings.append(decay(db(every(p, rate, max(0.005, 3 / lo))), max(0.005, 3 / lo)))
    return {"length s": round(length, 3), "attack": attack(mono, rate, at),
            "bands Hz": [int(round(float((lo * hi) ** 0.5))) for lo, hi in zip(EDGES, EDGES[1:])],
            "attack dB": first, "body dB": body, "tail dB": tail, "rings s": rings, "first 60 ms dB": fine,
            "pitch": pitch(mono, rate, at, length), "overtones": overtones(mono, rate, at, length),
            "splash": splash(x, rate, at, length)}
