# ESP32-S3 Hi-Fi USB DAC

ESP-IDF v6.1 firmware for an ESP32-S3 N16R8 USB DAC using a PCM5102A, plus a separate Windows WPF PEQ controller. Dokumentasi proyek berada di [documentation for agents/README.md](./documentation%20for%20agents/README.md).

## Status saat ini — diverifikasi 2026-12-06

- **Terverifikasi perangkat — `main` (`31f9676`, `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2`):** UAC2 stereo packed PCM24 (3-byte subslot), 44.1/48 kHz, adaptive isochronous OUT, tanpa feedback, CDC aktif, PID `0x8104`. Pengguna melaporkan playback Windows shared/exclusive dan Android berjalan, termasuk perpindahan 44.1/48 kHz. Tes Mornye shared 48 kHz dilaporkan tanpa “taser” sejak 2026-12-05; sesi Spotify 22+ menit sebelumnya juga dilaporkan bersih.
- **Terbuild, belum dites perangkat — `feature/dsp-smoothing` (`9240558`):** perubahan race-safe konfigurasi DSP dan telemetri waktu/beban DSP. USB/UAC2/I2S tetap mengikuti baseline `main`. Belum dites perangkat.
- **Terbuild, belum dites perangkat — `feature/windows-app` (`21277b7`):** aplikasi Windows WPF, tabel PEQ, koneksi CDC dan pembacaan state; belum ada grafik respons maupun UI preset. Belum dites perangkat.
- **Eksperimen ditunda — `exp/uac2-96k` (`fc2a13c`):** PID `0x8200`, mendukung 88.2 kHz (44.1/48/88.2). Target produk 96 kHz ditunda dan belum diimplementasikan. Jangan flash untuk penggunaan stabil atau app Windows; pengujian perangkat yang cukup untuk menyatakan dukungan tidak tersedia.

| Cabang | HEAD | Tujuan dan status | Firmware untuk tujuan tersebut |
|---|---|---|---|
| `main` | `31f9676` | Profil stabil; terverifikasi perangkat | Gunakan untuk pemakaian harian. |
| `feature/dsp-smoothing` | `9240558` | Pengembangan/telemetri DSP; terbuild, belum dites perangkat | Gunakan hanya untuk tes DSP setelah menyetujui flash; PID tetap `0x8104`. |
| `feature/windows-app` | `21277b7` | Aplikasi Windows; terbuild, belum dites perangkat | Branch ini tidak mengubah firmware. Untuk app gunakan firmware stabil `main` dengan PID `0x8104`. |
| `exp/uac2-96k` | `fc2a13c` | Eksperimen 88.2 kHz (44.1/48/88.2); target produk 96 kHz ditunda dan belum diimplementasikan | **Jangan flash untuk penggunaan app/stabil**; PID `0x8200`. |

Hash lengkap branch/tag dan langkah pemulihan ada di [HANDOVER.md](./documentation%20for%20agents/HANDOVER.md).

## App Windows

Source app berada di [`windows-app/` pada branch `feature/windows-app`](https://github.com/Dananjaya08/HIFI-Dac/tree/feature/windows-app/windows-app), terpisah dari firmware. Switch ke branch app dari worktree bersih sebelum build; app tidak disertakan pada branch dokumentasi ini. Memerlukan .NET 8 SDK:

```powershell
dotnet build .\windows-app\HifiDac.sln -c Release
dotnet test .\windows-app\HifiDac.sln -c Release
```

Jalankan dengan .NET 8 Desktop Runtime:

```powershell
dotnet run --project .\windows-app\HifiDac.App\HifiDac.App.csproj
```

Atau buka `windows-app\HifiDac.App\bin\Release\net8.0-windows\HifiDac.App.exe`. Build saat ini framework-dependent. App mendukung koneksi CDC, pembacaan state, edit 15 band, preamp, dan soundstage. Grafik respons frekuensi dan UI preset belum dikerjakan. Hardware testing app belum dilakukan.

## Hardware utama

- ESP32-S3 N16R8; PCM5102A melalui I2S: BCK GPIO 12, WS/LCK GPIO 13, DIN GPIO 14.
- USB native OTG: GPIO 19/20, membawa UAC2 + CDC.
- UART0 melalui CH343: GPIO 43/44, untuk log/flash; console 115200 baud. USB CDC control adalah port COM terpisah dari CH343.
- OLED I2C SDA/SCL GPIO 8/9; tombol GPIO 4–7.

Lihat [ARCHITECTURE.md](./documentation%20for%20agents/ARCHITECTURE.md), [PROTOCOL.md](./documentation%20for%20agents/PROTOCOL.md), [PROGRESS.md](./documentation%20for%20agents/PROGRESS.md), dan [KNOWLEDGE.md](./documentation%20for%20agents/KNOWLEDGE.md).
