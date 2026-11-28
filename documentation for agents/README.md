# ESP32-S3 High-Performance USB DAC + DSP

## 1. Project Overview
Firmware dan companion app untuk **ESP32-S3 (N16R8)** sebagai **USB DAC + Real-Time Audio DSP** standalone menggunakan **ESP-IDF v6.1**.

### Target Specifications
- **USB Audio**: UAC 2.0 Stereo **24-bit** (32-bit slot) @ **44.1 / 48 / 88.2 / 96 kHz** dengan **Asynchronous Explicit Feedback Endpoint**
- **DAC Output**: **PCM5102A** via I2S (`BCK=GPIO12`, `WS=GPIO13`, `DO=GPIO14`)
- **DSP Engine (Core 1)**:
  - **15-Band Parametric EQ (PEQ)** per kanal (menggunakan `esp-dsp` Xtensa S3 PIE SIMD `dsps_biquad_f32_aes3`)
  - **Soundstage Enhancing DSP**: Mid/Side Stereo Width + Bauer/Natural Headphone Crossfeed
  - **Preamp & Soft Limiter** untuk mencegah digital clipping
- **Flash Presets**: 8–10 preset EQ & Soundstage disimpan di **NVS Flash**
- **Hardware UI**: **OLED I2C 128×64** (`SSD1306` / `SSD1315`) + **4 Tombol** (UP, DOWN, OK/MENU, BACK/PRESET)
- **USB Control**: **USB Composite (UAC 2.0 + CDC-ACM)** melalui 1 kabel USB OTG untuk aplikasi **Desktop** & **Android**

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

## Aturan Perubahan dan Pemulihan dengan Git

- Sebelum mengubah firmware, periksa `git status`, diff, dan riwayat commit untuk memahami perubahan lokal serta menemukan versi stabil terakhir.
- Buat checkpoint Git yang dapat dipulihkan sebelum perubahan berisiko, terutama perubahan USB descriptor, TinyUSB, task/audio pipeline, atau perubahan yang akan di-flash ke perangkat.
- Jika perubahan menyebabkan regresi dan perlu rollback, gunakan Git untuk memulihkan hanya file terkait dari commit stabil yang telah diverifikasi. Jangan menulis ulang atau merekonstruksi kode versi lama secara manual.
- Jangan menghapus perubahan lokal pengguna atau memakai operasi destruktif seperti `git reset --hard`. Pertahankan perubahan yang tidak terkait dan periksa diff setelah pemulihan.
- Jika folder proyek belum menjadi repository Git atau tidak memiliki commit/checkpoint yang sesuai, jangan melakukan rollback dengan menulis ulang kode. Berhenti dan minta persetujuan pengguna untuk menyiapkan baseline Git atau menentukan langkah pemulihan lain.
- Setelah pemulihan, build terlebih dahulu. Flash hanya setelah build berhasil, kemudian verifikasi log boot dan perilaku perangkat; jangan menyatakan perangkat pulih hanya berdasarkan keberhasilan build/flash.

### USB Endpoints Allocation
| Endpoint | Tipe | Fungsi |
|---|---|---|
| `0x01` (OUT) | Isochronous | UAC 2.0 Audio Data (max 776 bytes/ms @ 96kHz/32-bit slot) |
| `0x81` (IN) | Isochronous | UAC 2.0 Async Feedback (FIFO count method) |
| `0x82` (IN) | Interrupt | CDC-ACM Notification |
| `0x03` (OUT) | Bulk | CDC-ACM Control RX (JSON commands) |
| `0x83` (IN) | Bulk | CDC-ACM Control TX (JSON responses) |
