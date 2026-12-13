# Audio DSP & I2S Batching Optimization Report

- **Date:** 2026-12-13
- **Target Hardware:** ESP32-S2 (no hardware FPU), 16 kHz / 16-bit stereo I2S (`I2S_NFRAMES = 240`, `I2S_NBUFFERS = 6`, 15.0 ms per DMA descriptor, 90.0 ms total DMA buffer)
- **Source File:** `src/ckt-defect/audio.cpp`
- **Baseline Commit:** `4e1ad93` (with `TP4`/`TP5` profiling probes from `971c315`)
- **Optimized Commit:** `280298d` (Pass 2 Audit Item 2.4)

---

## 1. Measurement Setup & Test Points

All oscilloscope measurements were taken during multi-word external SD card vocabulary playback (`16,000 Hz`, 16-bit PCM) under two DSP configurations:
- **0% DSP load:** White Noise = `0%`, Popcorn Noise = `0%`
- **100% DSP load:** White Noise = `100%`, Popcorn Noise = `100%`

| Test Point | GPIO | Signal Measured |
|---|---|---|
| **`TP4`** | `GPIO41` | `audioPump` active sample generation, noise DSP, and volume scaling |
| **`TP0`** | `GPIO4` | `i2s_channel_write()` execution and DMA blocking wait |
| **`TP5`** | `GPIO42` | `SdSound::getNextSample()` FatFs `f_read()` 2 KB SD card SPI refill (~every 64 ms) |
| **`TP2`** | `GPIO6` | `loopTask` 10 ms `timerTick` handler |

Each I2S DMA descriptor holds `240` stereo frames (`960` bytes = **15.0 ms** of audio at 16 kHz), so `audioPump` wakes every 15.0 ms to refill one freed DMA descriptor.

---

## 2. Before Measurements (Commit `4e1ad93`)

In the baseline firmware, `audioPump` ran a per-sample loop (16,000 iterations/sec) performing:
- Virtual `getNextSample()` plus two `millis()` calls per sample (32,000 calls/sec) for the 150 ms SD-removal timeout check.
- Mutex-locked `rand()` and single-precision `float` white noise, RTS popcorn probability division (`20.0f / currentFs`), scaling divisions, and a 4th-order Butterworth high-pass filter — all emulated in software on the FPU-less ESP32-S2 (`__addsf3`, `__subsf3`, `__mulsf3`, `__divsf3`, `__floatsisf`, `__floatunsisf`, `__fixsfsi`, `__ltsf2`).
- A 64-bit signed division (`__divdi3`) by `volumeLevels[VOL_STEP_NOM]` (`10000`) on every sample.
- A 4-byte `i2s_channel_write()` call per sample (240 driver calls per 15 ms burst = 16,000 calls/sec), and 1,440 four-byte calls during `PLAYER_FLUSHING`.

### Baseline Oscilloscope Results

| Measurement | 0% Noise / Popcorn | 100% Noise / Popcorn |
|---|---:|---:|
| **15 ms DMA burst (`TP4` cluster width)** | `1.90 ms` (`12.7%` CPU) | `4.64 ms` (`30.9%` CPU) |
| **Per-sample DSP + volume (`TP4` HIGH)** | `4.01 µs` | `15.4 µs` |
| **Per-call `i2s_channel_write()` overhead (`TP0` HIGH inside burst)** | `2.92 µs` (×240 = `701 µs`/burst) | `2.93 µs` (×240 = `703 µs`/burst) |
| **SD `f_read()` refill width (`TP5` HIGH, every ~64 ms)** | `4.50 ms` | `4.17 ms` |

At 100% noise/popcorn, steady-state `audioPump` compute consumed **30.9% CPU**, and bursts coinciding with a 2 KB SD `f_read()` reached **~8.8 ms out of 15 ms (~59% peak CPU)** in that window.

---

## 3. Optimizations Implemented (Commit `280298d`)

### 3.1 Fixed-Point Q24 4th-Order Butterworth High-Pass Filter (`Fc = 375 Hz @ 16 kHz`)
Replaced `struct Biquad` (`float`) with `struct BiquadQ24` using `int32_t` coefficients scaled by `2^24` (`16,777,216`) and `int32_t` filter state maintained in **Q8** (`sample × 256`) with a 64-bit MAC accumulator shifted right by 24:
- **Stage 1 (Q24):** `b0 = 13974750`, `b1 = -27949500`, `b2 = 13974750`, `a1 = -26350009`, `a2 = 12771808`
- **Stage 2 (Q24):** `b0 = 15025406`, `b1 = -30050812`, `b2 = 15025406`, `a1 = -28331064`, `a2 = 14993361`
- Exact `b0 + b1 + b2 == 0` in both stages preserves zero DC leakage.
- Verified against the original `float` filter over 32,000 samples of 100% white noise + 100% popcorn: **1.07 LSB RMS** difference (`max 3 LSB` out of 65,536, `-87 dB`) and **0 LSB** DC offset after a 1-second full-scale step.

### 3.2 Lock-Free PRNG & Batch-Precomputed Integer Parameters
- Replaced libc's mutex-locked `rand()` with an inline 32-bit `xorshift32` generator (`nextNoiseRand()`).
- Precomputed all scalar parameters **once per 120-frame batch** (133×/sec instead of 16,000×/sec):
  - `whiteGainQ15`: fixed-point white noise scale (`(noiseLevel * 32768 + 25000) / 50000`)
  - `rtsAmpQ8`: fixed-point RTS popcorn amplitude in Q8 (`(noiseLevel * 32768 * 256 + 5000) / 10000`)
  - `rtsThreshold`: integer 32-bit transition threshold (`(20ULL << 32) / currentFs`) for `~20` transitions/sec
  - `volQ15`: Q15 volume multiplier (`(curVolume * 32768 + 5000) / 10000`), replacing the per-sample 64-bit `__divdi3` division with `(static_cast<int64_t>(mixedValue) * volQ15) >> 15`
- Amortized the `millis()` 150 ms SD-removal timeout check from twice per sample (32,000×/sec) to once per 120-frame batch (~267×/sec).

### 3.3 Batched I2S Writes (`PLAY` and `FLUSH`)
- Added `I2S_BATCH_FRAMES = 120` (480 bytes = 7.5 ms = half of one 240-frame DMA descriptor):
  - `static uint32_t txBatch[120]` (480 bytes in `.bss`) accumulates up to 120 processed stereo frames per iteration and submits them in a single `i2s_channel_write()` call, reducing driver calls from **240 per 15 ms burst (16,000/sec)** to **2 per 15 ms burst (~133/sec)** while keeping `stopPlayer` latency at ≤ 7.5 ms.
  - `static const uint32_t zeroBatch[120] = {}` (Flash `.rodata`, 0 bytes RAM) batches `PLAYER_FLUSHING` DMA silence writes in 480-byte chunks instead of 4-byte writes.

### 3.4 Binary Verification
Inspecting `nm -u src/build/sketch/audio.cpp.o` confirmed **all soft-float library calls (`__addsf3`, `__subsf3`, `__mulsf3`, `__divsf3`, `__floatsisf`, `__floatunsisf`, `__fixsfsi`, `__ltsf2`) and `rand()` were completely eliminated** from `audio.cpp.o`.

---

## 4. After Measurements & Comparison (Commit `280298d`)

With batching, `TP4` pulses **twice per 15 ms DMA descriptor** (once per 120-sample batch), and `TP0` fires twice per 15 ms burst. Effective per-sample DSP time is `TP4 pulse width / 120`.

### Post-Optimization Oscilloscope Results

| Measurement | 0% Noise / Popcorn | 100% Noise / Popcorn |
|---|---:|---:|
| **15 ms DMA burst (`TP4` cluster width)** | `212 µs` (`1.4%` CPU) | `391 µs` (`2.6%` CPU) |
| **Per-batch DSP + volume (`TP4` HIGH, 120 samples)** | `107 µs` (`0.89 µs`/sample) | `199 µs` (`1.66 µs`/sample) |
| **Per-call `i2s_channel_write()` overhead (`TP0` HIGH, 480 bytes)** | `10.9 µs` (×2 = `21.8 µs`/burst) | `10.9 µs` (×2 = `21.8 µs`/burst) |
| **SD `f_read()` refill width (`TP5` HIGH, every ~64 ms)** | `3.96 ms` | `3.98 ms` |

### Before vs. After Summary

| Metric | Before (0%) | After (0%) | Improvement | Before (100%) | After (100%) | Improvement |
|---|---:|---:|---:|---:|---:|---:|
| **15 ms burst width** | `1,900 µs` (`12.7%` CPU) | **`212 µs`** (`1.4%` CPU) | **9.0× faster** | `4,640 µs` (`30.9%` CPU) | **`391 µs`** (`2.6%` CPU) | **11.9× faster** |
| **Per-sample DSP + volume** | `4.01 µs` | **`0.89 µs`** | **4.5× faster** | `15.4 µs` | **`1.66 µs`** | **9.3× faster** |
| **I2S write overhead / 15 ms** | `701 µs` (`240` calls) | **`21.8 µs`** (`2` calls) | **32× less** | `703 µs` (`240` calls) | **`21.8 µs`** (`2` calls) | **32× less** |
| **SD `f_read()` width** | `4.50 ms` | **`3.96 ms`** | `12%` faster | `4.17 ms` | **`3.98 ms`** | `5%` faster |

### Key Takeaways
- Steady-state `audioPump` CPU consumption at maximum noise/popcorn dropped by **11.9×** (**30.9% → 2.6% CPU**).
- Worst-case 15 ms descriptor windows (including a 2 KB SD `f_read()`) dropped from **~8.8 ms (~59% CPU)** down to **~4.37 ms (~29% CPU)**, leaving ample headroom for `loopTask`, LCD I2C traffic, and axle interrupts.
- RAM impact: `+480 bytes` `.bss` (`txBatch[120]`); `zeroBatch[120]` resides in Flash `.rodata`.
- Subjective listening tests confirmed indistinguishable audio, white noise, and popcorn sound quality.
