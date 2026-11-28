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
USB UAC2 RX (int32, 24-bit in 32-bit slot, interleaved L/R)
   │
   ▼
[1] De-interleave & Normalize -> float32 L[N], R[N] (-1.0 .. +1.0)
   │
   ▼
[2] Preamp Gain (linear gain dari dB, mencegah headroom clip saat boost PEQ)
   │
   ▼
[3] 15-Band Parametric EQ (RBJ Biquad Cascade)
   │   • Per band: Type (Peaking/LowShelf/HighShelf/LPF/HPF), Freq, Gain, Q, Enable
   │   • Eksekusi: dsps_biquad_f32_aes3() (Xtensa S3 PIE SIMD)
   │   • Update koefisien atomik / double-buffered saat parameter/sample-rate berubah
   │
   ▼
[4] Soundstage Enhancing DSP
   │   • Mid/Side Matrix: Mid = 0.5*(L+R), Side = 0.5*(L-R) * width
   │   • Bauer/Natural Crossfeed: 1st-order LPF (~700 Hz) cross-feed L↔R
   │
   ▼
[5] Master Digital Volume + Soft Clip / Limiter (tanh / clamp)
   │
   ▼
[6] Interleave & Scale -> int32_t (24-bit MSB-aligned in 32-bit I2S slot)
   │
   ▼
I2S DMA TX -> PCM5102A (GPIO 12/13/14)
```

---

## 3. CPU Budget @ 96 kHz Stereo
- **Available**: `240,000,000 / 96,000` = **2,500 cycles per stereo frame**
- **15-Band PEQ (30 biquads)**: ~12–18% Core 1 menggunakan `esp-dsp` S3 SIMD per blok 96 samples (1 ms)
- **Soundstage + Volume + Conversion**: ~5% Core 1
- **Total Core 1 Load**: < 25% (sangat aman untuk 24-bit/96kHz real-time tanpa drop)

---

## 4. NVS Flash Preset Storage
Namespace NVS: `"dac_presets"`
- `active_id` (`u8`): Index preset aktif (`0..9`)
- `preset_0` .. `preset_9` (`blob`): Struct `dac_preset_t` berisi:
  - `name[24]`
  - `preamp_db` (`float`)
  - `bands[15]` (`type`, `freq`, `gain_db`, `q`, `enabled`)
  - `stage` (`enabled`, `width`, `crossfeed`)

---

## 5. Safe Firmware Recovery

- Perubahan firmware harus memiliki checkpoint Git sebelum perubahan berisiko agar versi stabil dapat dipulihkan tanpa merekonstruksi kode secara manual.
- Saat regresi terjadi, identifikasi commit stabil dan pulihkan hanya file terkait melalui Git. Jangan menimpa perubahan lokal lain atau memakai reset destruktif.
- Jika belum tersedia repository atau checkpoint yang sesuai, hentikan rollback dan minta persetujuan pengguna untuk menyiapkan baseline Git/menentukan pemulihan.
- Build hasil pemulihan sebelum flash. Flash yang sukses hanya membuktikan penulisan firmware; pemulihan hardware baru terkonfirmasi setelah log boot dan fungsi perangkat diperiksa.

Lihat [README.md](./README.md) untuk prosedur operasional Git dan build/flash.
