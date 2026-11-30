# ESP32-S3 High-Performance USB DAC + DSP

## 1. Project Overview
Firmware dan companion app untuk **ESP32-S3 (N16R8)** sebagai **USB DAC + Real-Time Audio DSP** standalone menggunakan **ESP-IDF v6.1**.

### Target Specifications
- **Candidate diagnostic profile**: UAC 2.0 Stereo **packed 24-bit / 44.1 dan 48 kHz**, adaptive OUT endpoint tanpa feedback, PID `0x8104`; playback pada host masih menunggu tes pengguna.
- **Remaining product audio range (deferred)**: UAC 2.0 stereo sampai **24-bit / 96 kHz**; 88.2/96 kHz rates, termasuk 24-bit pada rate tersebut, belum diimplementasikan. Profil packed-24 44.1/48 kHz masih menunggu validasi host.
- **DAC Output**: **PCM5102A** via I2S (`BCK=GPIO12`, `WS=GPIO13`, `DO=GPIO14`)
- **DSP Engine (Core 1)**:
  - **15-Band Parametric EQ (PEQ)** per kanal; empat kontrol pengguna per band: filter, frequency, Q, dan gain (menggunakan `esp-dsp` Xtensa S3 PIE SIMD `dsps_biquad_f32_aes3`)
  - **Soundstage Enhancing DSP**: Mid/Side Stereo Width + Bauer/Natural Headphone Crossfeed
  - **USB volume/mute**: master dan kanal L/R diterapkan sebagai gain efektif per kanal
  - **Preamp & Soft Limiter** untuk mencegah digital clipping
- **Flash Presets**: 8–10 preset EQ & Soundstage disimpan di **NVS Flash**
- **Hardware UI**: **OLED I2C 128×64** (`SSD1306` / `SSD1315`) + **4 Tombol** (UP, DOWN, OK/MENU, BACK/PRESET)
- **USB Control**: **USB Composite (UAC 2.0 + CDC-ACM)** melalui 1 kabel USB OTG untuk aplikasi **Desktop** & **Android**

### Product Priorities
1. **Audio foundation**: preserve the 16/44.1 minimum through 24/96 maximum target and verify reliable class-compliant playback, including Windows shared mode.
2. **Easy app control**: expose the 15 PEQ bands and DSP settings in a straightforward companion app.
3. **Mini OLED UX**: improve the existing small-display UI later, after audio and app controls.
4. **Gaming mode (lowest priority)**: control the PCM5102A `FLT` input between GND and 3.3 V. GPIO assignment and board-level electrical behavior must be verified before implementation.

### Documentation
- [Architecture](./ARCHITECTURE.md): firmware and signal-path design.
- [Progress](./PROGRESS.md): chronological experiments and current validation status.
- [Knowledge](./KNOWLEDGE.md): durable technical findings, decisions, and product requirements.
- [CDC protocol](./PROTOCOL.md): JSON commands and effective volume/mute state semantics.

---

## 2. Hardware Pinout (ESP32-S3 N16R8)

> **Pin Terlarang (Jangan Digunakan):**
> - `GPIO 19, 20`: Native USB OTG (D-, D+)
> - `GPIO 26–32`: SPI Flash
> - `GPIO 35, 36, 37`: Octal PSRAM
> - `GPIO 0, 3, 45, 46`: Strapping pins

| Modul | Pin Modul | ESP32-S3 GPIO | Keterangan |
|---|---|---|---|
| **PCM5102A** | `BCK` | **GPIO 12** | I2S Bit Clock |
| | `LCK` (WS) | **GPIO 13** | I2S Word Select |
| | `DIN` | **GPIO 14** | I2S Data Out |
| | `SCK`, `FMT` | **GND** | Internal PLL clock, I2S standard format |
| | `XMT` | **3.3V** | Unmute |
| **OLED I2C** | `SDA` | **GPIO 8** | I2C Data (400 kHz, addr `0x3C`) |
| (`SSD1306/1315`) | `SCL` | **GPIO 9** | I2S/I2C Clock |
| | `VCC` / `GND` | **3.3V / GND** | Power OLED |
| **4 Tombol** | `KEY_UP` | **GPIO 4** | Active-LOW (internal pull-up) |
| | `KEY_DOWN` | **GPIO 5** | Active-LOW (internal pull-up) |
| | `KEY_OK` | **GPIO 6** | Active-LOW (Menu / Select) |
| | `KEY_BACK` | **GPIO 7** | Active-LOW (Back / Preset) |
| **USB DAC & Ctrl** | Native OTG | **GPIO 19 (D-), 20 (D+)** | Koneksi ke PC / Android |
| **Console / Flash** | UART0 CH343 | **GPIO 43 / 44** | Serial debug & flashing |

---

## 3. Build & Flash (ESP-IDF v6.1)

```powershell
# 1. Aktifkan environment ESP-IDF v6.1
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1

# 2. Masuk ke direktori project
Set-Location "e:\vibe code\esp32 high performance dac"

# 3. Build
idf.py build

# 4. Flash ke port UART (misal COM5)
idf.py -p COM5 flash monitor
```

Sebelum flash ulang, tutup serial monitor atau terminal lain yang sedang memakai COM tersebut. Untuk menghindari port tetap terkunci, build/flash dan monitor dapat dijalankan sebagai langkah terpisah.

### Build Diagnostik UAC2-Only

Untuk menguji apakah interface CDC pada USB composite mengganggu startup audio host, build profil terpisah tanpa CDC. Profil ini tetap menggunakan UAC2; AudioControl wajib tetap ada. Log serial tetap tersedia lewat UART0/CH343. Perintah ini memakai build directory dan `sdkconfig` terpisah, sehingga konfigurasi normal tidak berubah:

```powershell
idf.py -B build-uac-only -D "SDKCONFIG=sdkconfig.uac-only" -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.uac-only.defaults" build
```

Jangan flash profil diagnostik sebagai baseline. Jika diuji pada perangkat, aplikasi kontrol CDC tidak tersedia pada koneksi Native USB; setelah tes, kembali ke build normal dan verifikasi Android, Windows shared/exclusive, serta kontrol volume Windows.

## Aturan Perubahan dan Pemulihan dengan Git

- `main` adalah cabang stabil: pertahankan profil UAC2 packed 24-bit 44.1/48 kHz, PID `0x8104`; pekerjaan DSP, companion app, dan UI/UX OLED tetap dilakukan di sini.
- Eksperimen 88.2/96 kHz hanya dilakukan di `exp/uac2-96k`. Sinkronkan perubahan stabil dari `main` ke cabang eksperimen secara berkala setelah memastikan worktree bersih.
- Merge dari `exp/uac2-96k` ke `main` hanya setelah semua kriteria uji eksperimen terdokumentasi dan lulus, regresi profil stabil tidak ditemukan, serta perubahan ditinjau.
- Sebelum mengubah firmware, periksa `git status`, diff, dan riwayat commit untuk memahami perubahan lokal serta menemukan versi stabil terakhir.
- Buat checkpoint Git yang dapat dipulihkan sebelum perubahan berisiko, terutama perubahan USB descriptor, TinyUSB, task/audio pipeline, atau perubahan yang akan di-flash ke perangkat.
- Jika perubahan menyebabkan regresi dan perlu rollback, gunakan Git untuk memulihkan hanya file terkait dari commit stabil yang telah diverifikasi. Jangan menulis ulang atau merekonstruksi kode versi lama secara manual.
- Jangan menghapus perubahan lokal pengguna atau memakai operasi destruktif seperti `git reset --hard`. Pertahankan perubahan yang tidak terkait dan periksa diff setelah pemulihan.
- Jika folder proyek belum menjadi repository Git atau tidak memiliki commit/checkpoint yang sesuai, jangan melakukan rollback dengan menulis ulang kode. Berhenti dan minta persetujuan pengguna untuk menyiapkan baseline Git atau menentukan langkah pemulihan lain.
- Setelah pemulihan, build terlebih dahulu. Flash hanya setelah build berhasil, kemudian verifikasi log boot dan perilaku perangkat; jangan menyatakan perangkat pulih hanya berdasarkan keberhasilan build/flash.

### USB Endpoints Allocation
The table below describes the default composite profile. The `USB_DAC_UAC_ONLY` diagnostic profile advertises only audio endpoint `0x01`.

| Endpoint | Tipe | Fungsi |
|---|---|---|
| `0x01` (OUT) | Isochronous | UAC 2.0 Audio Data (current test profile: 16-bit / 48 kHz, adaptive) |
| `0x81` (IN) | — | Tidak dipakai pada profil tes adaptive saat ini |
| `0x82` (IN) | Interrupt | CDC-ACM Notification |
| `0x03` (OUT) | Bulk | CDC-ACM Control RX (JSON commands) |
| `0x83` (IN) | Bulk | CDC-ACM Control TX (JSON responses) |

### Windows UAC2 Driver Status

The DAC is recognized with Microsoft's inbox USB Audio 2.0 class driver (`usbaudio2.sys`); Device Manager showed Microsoft as provider and signer. No vendor driver installation is needed. Windows still loads this built-in driver, so “driver-free” means plug-and-play without a manually installed vendor driver.

Windows WASAPI exclusive playback and Android system-mixer playback are verified. The user confirms Windows shared-mode audio and endpoint volume control work with PID `0x8101` and the per-channel gain fix. No post-change USBPcap evidence is available; see [PROGRESS.md](./PROGRESS.md) for the test history.
