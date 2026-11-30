# System & DSP Architecture

## 1. Dual-Core Task Partitioning (240 MHz)

| Core | Task | Priority | Tanggung Jawab |
|---|---|---|---|
| **Core 0** | `usb_dev` | 5 | Menjalankan `tud_task()` TinyUSB (UAC2 + CDC-ACM) |
| **Core 0** | `cdc_ctrl` | 3 | Parsing perintah JSON dari Desktop/Android, update parameter DSP & NVS |
| **Core 0** | `ui_task` | 2 | Render OLED SSD1306/SSD1315 (~20 FPS) & polling/debounce 4 tombol |
| **Core 1** | `audio_dsp` | `max-2` | Real-time audio pipeline: USB RX → DSP → I2S DMA TX |

> **Aturan Memori**: Semua buffer DMA USB & I2S dan state DSP (`float` arrays, biquad delay lines) ditempatkan di **Internal SRAM** (bukan Octal PSRAM) untuk determinisme latensi nol-cache-miss.

---

## 2. Audio & DSP Signal Chain (Core 1)

```
USB UAC2 RX (16-bit PCM, 48 kHz, interleaved L/R; current test profile)
   │
   ▼
Convert signed 16-bit PCM to Q31/int32 (left-aligned)
   │
   ▼
[1] De-interleave & Normalize -> float32 L[N], R[N] (-1.0 .. +1.0)
   │
   ▼
[2] Preamp Gain (linear gain dari dB, mencegah headroom clip saat boost PEQ)
   │
   ▼
[3] 15-Band Parametric EQ (RBJ Biquad Cascade)
   │   • Four user controls per band: Filter, Frequency, Q, Gain
   │   • Eksekusi: dsps_biquad_f32_aes3() (Xtensa S3 PIE SIMD)
   │   • Update koefisien atomik / double-buffered saat parameter/sample-rate berubah
   │
   ▼
[4] Soundstage Enhancing DSP
   │   • Mid/Side Matrix: Mid = 0.5*(L+R), Side = 0.5*(L-R) * width
   │   • Bauer/Natural Crossfeed: 1st-order LPF (~700 Hz) cross-feed L↔R
   │
   ▼
[5] Per-channel Digital Volume + Soft Clip / Limiter (tanh / clamp)
    • Gain efektif L/R = volume master + volume kanal (Q8 dB), sebelum limiter
    • Snapshot gain stereo dilindungi critical section saat dibagikan antar-core
   │
   ▼
[6] Interleave & Scale -> int32_t (24-bit MSB-aligned in 32-bit I2S slot)
   │
   ▼
I2S DMA TX -> PCM5102A (GPIO 12/13/14)
```

---

## 3. USB Audio Interface (Current Diagnostic Profile)

- USB composite device: UAC2 audio control on interface 0, audio streaming on interface 1, and CDC-ACM control/data on interfaces 2–3.
- Candidate diagnostic USB PID: `0x8102` (VID:PID `303A:8102`); serial remains `S3DAC-0001`.
- Streaming interface 1 alt 0 is idle and has no audio endpoint. Alt 1 exposes one adaptive isochronous OUT endpoint (`0x01`) carrying stereo PCM16 at 44.1 or 48 kHz; no feedback endpoint is used.
- USB PCM16 samples are converted to Q31 before DSP. I2S remains stereo 32-bit slots; the USB bit depth does not change the I2S slot width.
- Host must select audio interface 1 alt 1 and send endpoint `0x01` data before the DSP/I2S path can produce audio. A capture with no such selection is a host/shared-endpoint startup failure, not evidence that the I2S writer received and lost audio.
- Windows may expose a 32-bit-float shared-engine mix format while the USB endpoint carries PCM16. These are different layers; the Windows audio engine normally converts between them.
- This is a diagnostic profile, not the final 24-bit/multi-rate product profile. PID `0x8102` was built, flashed, and booted; Windows/Android playback and repeated rate switching are still awaiting user tests. The previous PID `0x8101` firmware had user-confirmed Windows shared playback and volume control. See [PROGRESS.md](./PROGRESS.md) for the test history.

## 4. Product Requirements and Priorities

- **Audio range:** stereo UAC2, minimum 16-bit/44.1 kHz and maximum 24-bit/96 kHz. Planned common rates are 44.1, 48, 88.2, and 96 kHz; validate each advertised mode with hosts before calling it supported.
- **15-band PEQ:** each band exposes exactly four user-adjustable parameters: filter type, frequency, Q, and gain. Do not add a fifth per-band enable control to the user-facing interface without an explicit requirement change. The existing internal `enabled` field is an implementation detail to reconcile with this UI contract.
- **Companion app:** make the PEQ and DSP settings easy to adjust from desktop and Android control apps.
- **Mini OLED UX:** improve navigation and readability later, after the audio path and app controls are established.
- **Gaming mode (lowest priority):** switch the PCM5102A `FLT` input between GND and 3.3 V. GPIO selection and the breakout board's electrical connection must be checked before implementation.

## 5. CPU Budget @ 96 kHz Stereo (Product Target)
- **Available**: `240,000,000 / 96,000` = **2,500 cycles per stereo frame**
- **15-Band PEQ (30 biquads)**: ~12–18% Core 1 menggunakan `esp-dsp` S3 SIMD per blok 96 samples (1 ms)
- **Soundstage + Volume + Conversion**: ~5% Core 1
- **Total Core 1 Load**: < 25% (sangat aman untuk 24-bit/96kHz real-time tanpa drop)

---

## 6. NVS Flash Preset Storage
Namespace NVS: `"dac_presets"`
- `active_id` (`u8`): Index preset aktif (`0..9`)
- `preset_0` .. `preset_9` (`blob`): Struct `dac_preset_t` berisi:
  - `name[24]`
  - `preamp_db` (`float`)
  - `bands[15]` (`type`, `freq`, `q`, `gain_db`; the current internal `enabled` field is not a fifth user-facing control)
  - `stage` (`enabled`, `width`, `crossfeed`)

---

## 7. Safe Firmware Recovery

- Perubahan firmware harus memiliki checkpoint Git sebelum perubahan berisiko agar versi stabil dapat dipulihkan tanpa merekonstruksi kode secara manual.
- Saat regresi terjadi, identifikasi commit stabil dan pulihkan hanya file terkait melalui Git. Jangan menimpa perubahan lokal lain atau memakai reset destruktif.
- Jika belum tersedia repository atau checkpoint yang sesuai, hentikan rollback dan minta persetujuan pengguna untuk menyiapkan baseline Git/menentukan pemulihan.
- Build hasil pemulihan sebelum flash. Flash yang sukses hanya membuktikan penulisan firmware; pemulihan hardware baru terkonfirmasi setelah log boot dan fungsi perangkat diperiksa.

Lihat [README.md](./README.md) untuk prosedur operasional Git dan build/flash.
