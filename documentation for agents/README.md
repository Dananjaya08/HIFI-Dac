# ESP32-S3 USB DAC — Panduan Proyek dan Agen

## Status dan sumber kebenaran

Terakhir diverifikasi **2026-12-06**. Branch stabil `main` berada di `31f96764e9cf75ef32f5bc2a08056b615111df00` (tag `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2`). Hasil user-confirmed untuk profil ini: Windows shared/exclusive, Android, dan perpindahan 44.1/48 kHz. Tes terbaru Mornye dan Spotify dicatat sebagai laporan pengguna, bukan pengukuran independen.

| Branch | HEAD | Status | Gunakan/flash |
|---|---|---|---|
| `main` | `31f9676` | Stabil, terverifikasi perangkat | Flash untuk penggunaan normal; PID `0x8104`. |
| `feature/dsp-smoothing` | `9240558` | Perubahan metrik DSP terbuild, belum dites perangkat | Untuk tes DSP saja; firmware berbasis profil `0x8104`. |
| `feature/windows-app` | `21277b7` | App terbuild, belum dites perangkat | Tidak mengubah firmware; app mengharapkan CDC pada `0x8104`. |
| `exp/uac2-96k` | `fc2a13c` | Eksperimen 88.2 kHz (44.1/48/88.2); target produk 96 kHz ditunda dan belum diimplementasikan | Jangan flash untuk app atau pemakaian harian; PID `0x8200`. |

Tag baseline lama `baseline/uac2-pcm24-packed-44k-48k-pid8104` menunjuk `668428cfac703bba95e021dc9607c1e8cba017c5`. Tag baru `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2` menunjuk `31f96764e9cf75ef32f5bc2a08056b615111df00`; jangan memindahkan atau menghapus tag lama.

## Indeks dokumen

| Dokumen | Isi |
|---|---|
| [HANDOVER.md](./HANDOVER.md) | Panduan serah-terima lengkap (bagian a–m): branch, hardware, build/flash, status fitur, risiko, dan tes tertunda. |
| [ARCHITECTURE.md](./ARCHITECTURE.md) | Arsitektur firmware/DSP, konkurensi, telemetri, dan app Windows. |
| [PROTOCOL.md](./PROTOCOL.md) | Seluruh perintah CDC JSON, framing, respons, rentang input dan batas API. |
| [PROGRESS.md](./PROGRESS.md) | Snapshot status terbaru dan riwayat eksperimen/tes. |
| [KNOWLEDGE.md](./KNOWLEDGE.md) | Temuan hardware/host, keputusan teknis dan batas bukti. |
| [README root](../README.md) | Ringkasan status, branch aktif dan quick start. |

## Pinout ESP32-S3 N16R8

| Bagian | GPIO / koneksi | Catatan |
|---|---|---|
| PCM5102A BCK / WS(LCK) / DIN | 12 / 13 / 14 | Output I2S; slot I2S stereo 32-bit. |
| PCM5102A SCK, FMT, XMT | GND, GND, 3.3 V | Sesuai sambungan yang didokumentasikan untuk modul ini. |
| OLED SDA / SCL | 8 / 9 | I2C 400 kHz, alamat `0x3C`. |
| Tombol UP/DOWN/OK/BACK | 4 / 5 / 6 / 7 | Active-low, pull-up internal. |
| Native USB OTG D-/D+ | 19 / 20 | UAC2 + CDC; kabel USB ke PC/Android. |
| UART0 CH343 TX/RX | 43 / 44 | Log dan flashing, bukan port CDC aplikasi. |

Jangan gunakan GPIO 19/20 untuk periferal lain, GPIO 26–32 (flash), GPIO 35–37 (octal PSRAM), atau strapping GPIO 0/3/45/46.

## Build, flash, dan monitor firmware

Gunakan ESP-IDF **v6.1** dan profile PowerShell instalasi lokal:

```powershell
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1
Set-Location "E:\vibe code\esp32 high performance dac"
idf.py build
idf.py -p COM5 flash
idf.py -p COM5 monitor
```

Tutup monitor/terminal yang sedang memakai COM sebelum flash. **COM CH343/UART0 115200** membawa log dan esptool. **CDC-ACM** adalah interface USB native composite dengan Virtual COM terpisah untuk perintah JSON; baud virtual tidak menentukan framing atau throughput USB.

Pilihan firmware:

- Pemakaian harian dan tes kompatibilitas host: checkout `main` / `31f9676`, PID `0x8104`.
- Eksperimen DSP: `feature/dsp-smoothing` / `9240558`, masih belum dites perangkat.
- Tes app: jalankan app `feature/windows-app` dengan firmware `main` PID `0x8104`; jangan flash source app.
- `exp/uac2-96k` PID `0x8200` hanya eksperimen ditunda; jangan gunakan untuk app.

Build diagnostik UAC2 tanpa CDC memakai konfigurasi/build terpisah:

```powershell
idf.py -B build-uac-only -D "SDKCONFIG=sdkconfig.uac-only" -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.uac-only.defaults" build
```

Profil ini tidak menyediakan CDC control pada USB native dan bukan baseline pemakaian. Setiap build IDF dapat menambahkan blok komentar otomatis pada `sdkconfig`; pulihkan hanya perubahan build-generated sebelum commit dengan `git checkout -- sdkconfig` dan pastikan `git diff -- sdkconfig` kosong. Jangan membuang perubahan pengguna yang bukan hasil build.

## App Windows

App terpisah di [`windows-app/` pada branch `feature/windows-app`](https://github.com/Dananjaya08/HIFI-Dac/tree/feature/windows-app/windows-app), WPF/MVVM, .NET 8, `CommunityToolkit.Mvvm`, `System.IO.Ports`, dan WMI. Switch ke branch app dari worktree bersih sebelum menjalankan perintah build/test:

```powershell
dotnet build .\windows-app\HifiDac.sln -c Release
dotnet test .\windows-app\HifiDac.sln -c Release
dotnet run --project .\windows-app\HifiDac.App\HifiDac.App.csproj
```

Output framework-dependent: `windows-app\HifiDac.App\bin\Release\net8.0-windows\HifiDac.App.exe`; diperlukan .NET 8 Desktop Runtime. Pada `feature/windows-app` (`21277b7`) tersedia koneksi/state, editor band 15, preamp dan stage; grafik serta UI preset belum dikerjakan. 17 tes unit lulus pada build terakhir yang tercatat, tetapi app belum dites pada perangkat.

## Aturan kerja Git/agen

- Sebelum pindah branch, periksa `git status --short`; tracked worktree harus bersih. Jangan stash atau membuang perubahan yang bukan milik tugas.
- `main` hanya memuat firmware yang stabil dan sudah divalidasi; semua eksperimen di branch khusus.
- Untuk tugas besar, baca dokumentasi dan source dahulu (Langkah 0), ringkas temuan/ketidakpastian, dan tunggu persetujuan bila diminta.
- Satu commit untuk satu perubahan kecil yang dapat dibangun/diperiksa sendiri; berhenti dan laporkan sesuai batas yang diminta.
- Stage file dengan path eksplisit. Jangan gunakan `git add -A`, `git add .`, `--force`, `git push --all`, atau `git push --tags`.
- Jangan commit `sdkconfig` yang berubah hanya akibat build. Jangan mengubah descriptor, PID, ukuran paket/FIFO, timing I2S atau format JSON CDC tanpa persetujuan eksplisit.
- Setelah build/flash, pisahkan fakta build dari hasil perangkat. Build sukses bukan bukti firmware berjalan; tulis hasil hardware hanya jika ada log/capture atau laporan pengguna.
- Jangan publish USBPcap captures berisi payload audio.

## USB endpoint composite stabil

Endpoint di bawah berlaku untuk default UAC2+CDC pada `main`:

| Endpoint | Fungsi |
|---|---|
| `0x01 OUT` | UAC2 adaptive isochronous packed PCM24 stereo |
| `0x82 IN` | CDC notification interrupt |
| `0x03 OUT` | CDC bulk request JSON |
| `0x83 IN` | CDC bulk response JSON |
| `0x81 IN` | Tidak dipakai oleh profile adaptive ini |

Endpoint max audio 294 byte dan software USB OUT FIFO 32 paket (9,408 byte). Hitungan FIFO hardware dan bukti historis ada di [KNOWLEDGE.md](./KNOWLEDGE.md) / [PROGRESS.md](./PROGRESS.md); jangan simpulkan akar kegagalan 392 byte hanya dari hitungan.
