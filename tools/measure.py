"""Play test signals to LowLatency Audio TX and record the PCM5102A output through
an audio interface input. Reports latency (PC -> wireless -> interface input),
THD+N at 1 kHz, frequency response and dropouts.

usage: python tools/measure.py ["input device name"]
  The input device name is matched as a substring of the WASAPI device names
  (default: "Input 1/2 (Minifuse 2)").
"""
import sys
import threading
import numpy as np
import sounddevice as sd

FS_OUT = 48000


def find(name, kind):
    for i, d in enumerate(sd.query_devices()):
        api = sd.query_hostapis(d['hostapi'])['name']
        ch = d['max_output_channels'] if kind == 'out' else d['max_input_channels']
        if api == 'Windows WASAPI' and name in d['name'] and ch >= 2:
            return i, int(d['default_samplerate'])
    raise SystemExit(f'device not found: {name}')


OUT, _ = find('LowLatency Audio TX', 'out')
INP, FS_IN = find(sys.argv[1] if len(sys.argv) > 1 else 'Input 1/2 (Minifuse 2)', 'in')

# ---- test signal (mono, sent to both channels) ----
def sec(s):
    return int(s * FS_OUT)


parts, marks = [], {}
t_click = np.arange(sec(0.004)) / FS_OUT
click = 0.5 * np.sin(2 * np.pi * 2000 * t_click) * np.hanning(len(t_click))
parts.append(np.zeros(sec(1.0)))
marks['clicks'] = []
for k in range(10):
    marks['clicks'].append(sum(map(len, parts)))
    parts += [click, np.zeros(sec(0.3) - len(click))]
marks['sine'] = sum(map(len, parts))
t = np.arange(sec(3.0)) / FS_OUT
parts.append(0.5 * np.sin(2 * np.pi * 1000 * t))
parts.append(np.zeros(sec(0.3)))
marks['sweep'] = sum(map(len, parts))
T = 3.0
t = np.arange(sec(T)) / FS_OUT
f0, f1 = 20.0, 20000.0
k_ = np.log(f1 / f0)
parts.append(0.25 * np.sin(2 * np.pi * f0 * T / k_ * (np.exp(t / T * k_) - 1)))
parts.append(np.zeros(sec(0.3)))
marks['silence'] = sum(map(len, parts))
parts.append(np.zeros(sec(2.0)))
sig = np.concatenate(parts).astype(np.float32)
sig2 = np.stack([sig, sig], 1)

# ---- play + record with stream timestamps ----
rec, t0 = [], {}
pos = [0]
done = threading.Event()


def out_cb(outdata, frames, time, status):
    if 'out' not in t0:
        t0['out'] = time.outputBufferDacTime
    n = min(frames, len(sig2) - pos[0])
    outdata[:n] = sig2[pos[0]:pos[0] + n]
    outdata[n:] = 0
    pos[0] += frames
    if pos[0] >= len(sig2) + FS_OUT // 2:
        done.set()


def in_cb(indata, frames, time, status):
    if 'in' not in t0:
        t0['in'] = time.inputBufferAdcTime
    rec.append(indata.copy())


with sd.InputStream(device=INP, samplerate=FS_IN, channels=2, dtype='float32',
                    callback=in_cb, blocksize=0):
    with sd.OutputStream(device=OUT, samplerate=FS_OUT, channels=2,
                         dtype='float32', callback=out_cb, blocksize=0):
        done.wait(timeout=len(sig2) / FS_OUT + 5)

x = np.concatenate(rec)
ch = int(np.argmax(np.sqrt(np.mean(x ** 2, 0))))
y = x[:, ch]
print(f'recorded {len(y) / FS_IN:.1f} s from input {ch + 1}, fs {FS_IN}')

# ---- latency: locate each click in the recording ----
def in_index(out_idx):  # recording index where an output sample would land with zero latency
    t = t0['out'] + out_idx / FS_OUT
    return (t - t0['in']) * FS_IN


tc = np.arange(int(0.004 * FS_IN)) / FS_IN
ref = np.sin(2 * np.pi * 2000 * tc) * np.hanning(len(tc))
lat = []
for m in marks['clicks']:
    a = int(in_index(m))
    seg = y[max(a, 0):max(a, 0) + int(0.2 * FS_IN)]
    c = np.correlate(seg, ref, 'valid')
    env = np.abs(c)
    if env.max() < 1e-3:
        continue
    j = int(np.argmax(env))
    lat.append((max(a, 0) + j - in_index(m)) / FS_IN * 1000)
lat = np.array(lat)
if len(lat):
    print(f'latency PC->wireless->input: median {np.median(lat):.1f} ms '
          f'(min {lat.min():.1f}, max {lat.max():.1f}, n={len(lat)})')

# ---- 1 kHz THD+N ----
a = int(in_index(marks['sine'])) + int(0.5 * FS_IN)
s = y[a:a + FS_IN]
w = np.blackman(len(s))
S = np.abs(np.fft.rfft(s * w)) ** 2
f = np.fft.rfftfreq(len(s), 1 / FS_IN)
fund = (f > 980) & (f < 1020)
band = (f > 20) & (f < 20000)
p_f = S[fund].sum()
p_rest = S[band & ~fund].sum()
print(f'1 kHz level {20 * np.log10(np.sqrt(np.mean(s ** 2)) * np.sqrt(2) + 1e-12):.1f} dBFS(in), '
      f'THD+N {10 * np.log10(p_rest / p_f):.1f} dB')
h = [S[(f > 1000 * n - 20) & (f < 1000 * n + 20)].sum() for n in range(2, 6)]
print('harmonics 2..5: ' + ', '.join(f'{10 * np.log10(v / p_f):.0f}' for v in h) + ' dB')

# ---- frequency response from the sweep (level per 1/3 octave) ----
a = int(in_index(marks['sweep']))
sw = y[a:a + int(T * FS_IN)]
inst = []
for fc in [30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 15000, 18000, 20000]:
    tt = T * np.log(fc / f0) / k_
    i = int(tt * FS_IN)
    win = sw[max(i - 400, 0):i + 400]
    inst.append((fc, 20 * np.log10(np.sqrt(2 * np.mean(win ** 2)) / 0.25 + 1e-12)))
ref1k = dict(inst)[1000]
print('response (dB re 1 kHz): ' + ', '.join(f'{fc}:{v - ref1k:+.1f}' for fc, v in inst))

# ---- noise floor and dropouts ----
a = int(in_index(marks['silence'])) + int(0.3 * FS_IN)
nz = y[a:a + int(1.5 * FS_IN)]
print(f'noise floor (silence) {20 * np.log10(np.sqrt(np.mean(nz ** 2)) + 1e-12):.1f} dBFS(in)')
N = np.abs(np.fft.rfft(nz * np.hanning(len(nz)))) ** 2
fn = np.fft.rfftfreq(len(nz), 1 / FS_IN)
top = np.argsort(N)[::-1][:6]
print('noise peaks: ' + ', '.join(f'{fn[i]:.0f}Hz' for i in sorted(top)))
for lo, hi in [(20, 200), (200, 2000), (2000, 20000)]:
    m = (fn >= lo) & (fn < hi)
    print(f'  noise {lo}-{hi} Hz: {10 * np.log10(N[m].sum() / N[(fn >= 20) & (fn < 20000)].sum()):.1f} dB of total')
# dropout: sudden near-zero stretches inside the sine
a = int(in_index(marks['sine'])) + int(0.1 * FS_IN)
s = np.abs(y[a:a + int(2.8 * FS_IN)])
env = np.convolve(s, np.ones(48) / 48, 'same')
drops = np.sum(env < 0.1 * np.median(env))
print(f'dropout samples in sine: {drops}')
