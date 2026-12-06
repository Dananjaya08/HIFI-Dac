# Handover Proyek ESP32-S3 Hi-Fi USB DAC

Dokumen ini merangkum keadaan proyek untuk pengguna atau agen baru tanpa perlu membaca riwayat chat. Terakhir diverifikasi **2026-12-06**. Branch firmware stabil adalah `main` @ `31f96764e9cf75ef32f5bc2a08056b615111df00`; branch DSP `feature/dsp-smoothing` @ `9240558f211a155c56daa7fc0d1ed9b4d0aabc27`; branch app `feature/windows-app` @ `21277b7c8183fb35ae17b740342b52c15435132e`; eksperimen `exp/uac2-96k` @ `fc2a13ce1b3e261290109f6fadea32c5ac0474ee`. Hasil perangkat pada main berasal dari laporan pengguna dan bukti historis yang dirujuk; branch DSP dan app belum dites di perangkat.

## a. Ringkasan

Proyek ini adalah USB DAC berbasis ESP32-S3 dengan input audio USB UAC2, kontrol DSP lewat CDC JSON, pemrosesan audio/PEQ di Core 1, output I2S ke PCM5102A, serta UI OLED. Profil stabil pada `main` @ `31f9676` adalah stereo packed PCM24 3-byte, 44.1/48 kHz, PID `0x8104`; pengguna mengonfirmasi Windows shared/exclusive dan Android playback serta pergantian sample rate. Pengembangan DSP race-safe/telemetri dan app WPF ada di branch terpisah dan sudah terbuild tetapi belum diuji pada perangkat. App Windows belum memiliki grafik respons atau UI preset.

## b. Peta repositori

Status terakhir diverifikasi 2026-12-06 terhadap `main` @ `31f9676`.

| Path | Fungsi |
|---|---|
| `main/main.c` | Inisialisasi USB/I2S/task, konversi PCM, diagnosa/status line, dan tugas CDC. |
| `main/usb_descriptors.c` | Descriptor UAC2/CDC serta VID/PID dan string perangkat. |
| `main/dsp_engine.c`, `main/dsp_engine.h` | Konfigurasi DSP, RBJ PEQ 15 band, preamp, stage, dan processing; branch smoothing menambahkan snapshot race-safe dan telemetri. |
| `main/cdc_protocol.c`, `main/cdc_protocol.h` | Parsing/perintah JSON CDC dan response. |
| `main/preset_nvs.c`, `main/preset_nvs.h` | Sepuluh slot preset di NVS. |
| `main/oled_ui.c`, `main/oled_ui.h` | SSD1306/SSD1315 dan navigasi tombol. |
| `components/` | Komponen yang dikelola ESP-IDF, termasuk TinyUSB dan esp-dsp sesuai manifest. |
| `sdkconfig`, `sdkconfig.defaults` | Konfigurasi ESP-IDF. Build dapat menambahkan komentar generated pada `sdkconfig`. |
| `documentation for agents/` | Dokumentasi protokol, arsitektur, progress, knowledge, dan handover ini. |
| `windows-app/` | Source .NET 8 WPF app, serial/protocol layer, dan test project; ada pada `feature/windows-app` @ `21277b7`. |
| `tools/` | Tool diagnostik proyek, termasuk skrip debug OLED historis. |

## c. Branch dan tag

Status branch/tag diverifikasi 2026-12-06.

| Nama | Hash target | Tujuan dan status |
|---|---|---|
| `main` | `31f96764e9cf75ef32f5bc2a08056b615111df00` | Baseline stabil, profil USB PID `0x8104`; terverifikasi perangkat menurut pengguna. |
| `feature/dsp-smoothing` | `9240558f211a155c56daa7fc0d1ed9b4d0aabc27` | Konfigurasi DSP race-safe dan timing/load telemetry; terbuild, belum dites perangkat; belum berisi smoothing. |
| `feature/windows-app` | `21277b7c8183fb35ae17b740342b52c15435132e` | App WPF/MVVM dengan CDC, koneksi dan kontrol dasar; terbuild, belum dites perangkat. |
| `exp/uac2-96k` | `fc2a13ce1b3e261290109f6fadea32c5ac0474ee` | Eksperimen 88.2 kHz (44.1/48/88.2), PID `0x8200`; target produk 96 kHz ditunda dan belum diimplementasikan. Jangan dipakai untuk stabil/app. |
| `baseline/uac2-pcm24-packed-44k-48k-pid8104` | `668428cfac703bba95e021dc9607c1e8cba017c5` | Tag baseline lama. Jangan dipindahkan/dihapus. |
| `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2` | `31f96764e9cf75ef32f5bc2a08056b615111df00` | Baseline baru, sama dengan `main` pada verifikasi ini. |

Aturan: `main` harus tetap berisi profil stabil yang tervalidasi. Eksperimen firmware/app harus di branch terpisah dan tiap commit kecil harus bisa dibangun/diperiksa sendiri. Jangan pindah branch sebelum `git status --short` memastikan tidak ada perubahan tracked yang belum diamankan. Jangan merge eksperimen tanpa persetujuan dan verifikasi hardware.

## d. Hardware dan pemetaan profil

Pinout diverifikasi dari dokumentasi/sumber pada `main` @ `31f9676`, 2026-12-06. Nama board vendor atau nomor revisi board belum terverifikasi; dokumentasi menyebut ESP32-S3 N16R8.

| Fungsi | Sambungan |
|---|---|
| ESP32-S3 | Modul/board ESP32-S3 N16R8; model board komersial perlu konfirmasi pengguna. |
| PCM5102A BCK / WS(LCK) / DIN | GPIO 12 / 13 / 14; I2S output stereo slot 32-bit. |
| PCM5102A SCK / FMT / XMT | GND / GND / 3.3 V, sesuai wiring terdokumentasi untuk modul ini. |
| OLED SDA / SCL | GPIO 8 / 9, I2C 400 kHz, alamat `0x3C`. |
| Tombol UP/DOWN/OK/BACK | GPIO 4 / 5 / 6 / 7, active-low dengan pull-up internal. |
| USB native OTG D−/D+ | GPIO 19 / 20; UAC2 + CDC-ACM. |
| UART0 CH343 TX/RX | GPIO 43 / 44; console/log dan flash, 115200 baud. |

Profil USB dan hasil yang diketahui; riwayat detail ada di [PROGRESS.md](./PROGRESS.md) dan [KNOWLEDGE.md](./KNOWLEDGE.md):

| PID | Profil yang pernah diuji | Hasil yang dapat dinyatakan |
|---|---|---|
| `0x8100` | UAC2 PCM16/48 kHz pada rangkaian eksperimen historis; ada juga build diagnostik UAC-only. | Shared-mode Media Player tidak memulai alt 1 pada capture historis; exclusive memulai stream. Capture UAC-only juga tidak memperbaiki percobaan shared tersebut. Bukan profil saat ini. |
| `0x8101` | PCM16/48 kHz, PID diganti dalam tes cache endpoint Windows. | Pengguna melaporkan playback Windows shared tanpa exclusive; kemudian pengguna juga mengonfirmasi perbaikan kontrol volume. Bukan profil saat ini. |
| `0x8102` | PCM16, rate 44.1/48 kHz. | Build/flash pernah diverifikasi; pengguna mengatakan sudah menguji tetapi hasil spesifik tidak tersedia. Angka OLED Android sekitar −15 dB berasal dari profil historis ini. |
| `0x8103` | PCM24 dalam slot 4-byte, endpoint maksimum 392 byte. | Pengguna melaporkan Windows tidak mendeteksi DAC dan Android tetap memakai speaker ponsel. Batas FIFO adalah hipotesis penyebab, belum terbukti. |
| `0x8104` | Packed PCM24 3-byte, 44.1/48 kHz, adaptive OUT tanpa feedback, CDC aktif. | `main` stabil. Pengguna mengonfirmasi Windows shared/exclusive, Android, dan pergantian 44.1/48 kHz. Mornye shared 48 kHz dilaporkan tanpa “taser” sejak sehari sebelum 2026-12-06; Spotify 22+ menit sebelumnya juga dilaporkan bersih. |
| `0x8200` | Eksperimen 88.2 kHz (44.1/48/88.2) di `exp/uac2-96k`. | Target produk 96 kHz ditunda dan belum diimplementasikan; belum ada hasil hardware cukup untuk menyatakan dukungan 88.2 kHz. Jangan flash untuk app Windows atau penggunaan harian. |

## e. Build, flash, monitor, dan pemulihan baseline

Langkah berikut diverifikasi terhadap dokumentasi build `main` @ `31f9676`, 2026-12-06. Gunakan ESP-IDF v6.1 di PowerShell:

```powershell
. C:\Espressif\tools\Microsoft.v6.1.PowerShell_profile.ps1
Set-Location "E:\vibe code\esp32 high performance dac"
idf.py build
idf.py -p COM5 flash
idf.py -p COM5 monitor
```

Tutup serial monitor sebelum memakai port untuk flash. Ganti `COM5` dengan nomor port CH343 yang benar. **CH343/UART0 @ 115200** membawa esptool dan ESP-IDF log; **USB CDC-ACM** adalah Virtual COM terpisah pada USB native dan membawa JSON control. Baud virtual COM tidak mengatur framing atau throughput USB.

Pilih firmware:

- Stabil/pemakaian harian: `main` @ `31f9676`, PID `0x8104`.
- Menguji timing DSP: `feature/dsp-smoothing` @ `9240558`, hanya setelah menyetujui risiko karena belum dites perangkat.
- Menjalankan app: app dari `feature/windows-app` @ `21277b7` dengan firmware `main` PID `0x8104`; jangan flash branch app sebagai firmware baru.
- Jangan flash `exp/uac2-96k` PID `0x8200` untuk pemakaian stabil atau app.

Pemulihan baseline tanpa membuang perubahan:

1. Pastikan `git status --short`; amankan perubahan tracked milik sendiri secara benar dan jangan menyentuh direktori untracked.
2. Dari worktree bersih, `git switch main`; verifikasi `git rev-parse HEAD` sama dengan `31f96764e9cf75ef32f5bc2a08056b615111df00` atau checkout tag `baseline/uac2-pcm24-packed-44k-48k-pid8104-v2`.
3. Build dan flash dengan perintah di atas, lalu periksa log boot dan profil PID yang terdeteksi host.
4. Jangan menggunakan `git reset --hard` untuk pemulihan. Tiap build ESP-IDF dapat menambahkan komentar otomatis ke `sdkconfig`; periksa `git diff -- sdkconfig` dan jangan commit perubahan generated. Jangan membuang perubahan `sdkconfig` yang bukan hasil build.

App Windows (branch `feature/windows-app` @ `21277b7`) memerlukan .NET 8 SDK:

```powershell
dotnet build .\windows-app\HifiDac.sln -c Release
dotnet test .\windows-app\HifiDac.sln -c Release
dotnet run --project .\windows-app\HifiDac.App\HifiDac.App.csproj
```

Output framework-dependent di `windows-app\HifiDac.App\bin\Release\net8.0-windows\HifiDac.App.exe`; perlu .NET 8 Desktop Runtime. Build terakhir yang tercatat: 17 tes lulus, 0 warning. Status ini bukan hasil tes perangkat.

## f. Cara bekerja dengan agen

Aturan kerja diverifikasi dari panduan repo dan permintaan pengguna, 2026-12-06; baseline aturan `main` @ `31f9676`.

- Gunakan GitHub Copilot free tier di VS Code sesuai akses pengguna; jangan mengasumsikan akses/fitur berbayar.
- Langkah 0: baca dokumentasi yang terkait dan source of truth. Laporkan ringkasan, asumsi, dan yang belum jelas sebelum mulai coding bila diminta pengguna.
- Jangan mengubah firmware, format JSON, descriptor, PID, atau jalur USB/I2S di luar scope yang disetujui.
- Satu commit untuk satu perubahan kecil. Setelah batas tahap/commit yang diminta, berhenti dan laporkan.
- Sebelum pindah branch, cek `git status --short`. Jangan stash atau membuang pekerjaan orang lain.
- Stage file dengan path eksplisit. Jangan gunakan `git add -A` atau `git add .`; jangan force-push, push `--all`, atau push tags.
- Jangan commit `sdkconfig` yang hanya berubah akibat build. Pisahkan hasil build dari hasil tes hardware dan jangan menyebut fitur “berfungsi” jika hanya terbuild.
- Jangan publish USBPcap capture karena dapat memuat payload audio.

## g. Keadaan DSP

Sumber: `main/dsp_engine.c` di `main` @ `31f9676` dan `feature/dsp-smoothing` @ `9240558`; terakhir diverifikasi 2026-12-06.

- `main` belum memiliki race-safe snapshot konfigurasi pada implementasi yang ditambahkan branch DSP.
- Pada `feature/dsp-smoothing`, setter melindungi `pending_cfg` dengan `pending_cfg_mux`, menaikkan versi, dan menyertakan sample-rate handoff di lock yang sama. `dsp_engine_process_i32` menyalin snapshot/version di lock singkat; `rebuild_runtime_coeffs` dilakukan setelah lock dilepas. Tidak ada smoothing baru.
- Telemetri menghitung cycle count untuk durasi satu pemanggilan `dsp_engine_process_i32` dan subinterval rebuild, dikonversi memakai frekuensi CPU aktual. Itu waktu dinding termasuk interrupt/critical section; `dsp_max_us` adalah batas atas.
- Status line branch DSP: `dsp_avg_us`, `dsp_max_us`, `dsp_budget_us`, `rebuild_max_us`, `dsp_load_max_permille`, `dsp_frames_max`. Load maksimum dinormalisasi terhadap budget call masing-masing; budget berdasarkan frame terakhir bukan milik maksimum waktu.
- Hasil konfigurasi race-safe dan telemetry: **terbuild, belum dites perangkat**. Belum boleh menyimpulkan headroom CPU atau bebas klik.
- Biquad yang digunakan adalah Direct Form II. Rencana PEQ adalah dua rantai filter dengan state terpisah dan crossfade, bukan interpolasi koefisien langsung. `clampf` membatasi finite values, tidak membersihkan NaN.
- `save_preset` commit data ke NVS flash. Dampak saat audio berlangsung belum diukur dan berpotensi menyebabkan klik/drop.

## h. Keadaan app Windows

Source: `feature/windows-app` @ `21277b7`, terakhir diverifikasi 2026-12-06. App belum dites di perangkat.

- WPF/.NET 8/MVVM. `HifiDac.Control` memisahkan serial/protokol dari view; WMI mendeteksi `VID_303A&PID_8104` lewat `PNPDeviceID`, mengambil nomor COM dari `Name` regex `\((COM\d+)\)`, dan menyediakan fallback daftar port manual. `DeviceID` bukan nama COM.
- Serial membuka port dengan DTR aktif; baud 115200 untuk CDC Virtual COM. Satu request aktif pada satu waktu, timeout 500 ms, satu retry lalu disconnect. Receive buffer dibuang sebelum request/retry untuk menolak baris stale. Coalescer menyimpan update terakhir per band/preamp/stage, meminimalkan update tak berubah, dan menjaga jeda minimum 40 ms.
- UI yang ada: connect/disconnect, status dan refresh port, baca penuh state saat connect, sample rate, 15 band, preamp, dan stage. Seed state mencegah pengiriman balik saat populasi state. Kabel dicabut ditangani sebagai disconnect.
- Belum ada grafik respons frekuensi dan UI list/load/save preset. Firmware untuk app adalah `main` PID `0x8104`, bukan `exp/uac2-96k`.
- Build Release/test terakhir yang dicatat adalah 17 tes lulus dan 0 warning; hardware test tetap belum dilakukan.

## i. Masalah terbuka dan risiko

Status terakhir 2026-12-06. Profil stabil merujuk `main` @ `31f9676`, kecuali disebut lain.

| Isu | Status dan batas bukti |
|---|---|
| “Taser” / jeda audio dan lubang `rx_delta` | Mornye shared 48 kHz dilaporkan tanpa “taser” sejak 2026-12-05; Spotify >22 menit juga dilaporkan bersih. Laporan ini belum disertai log yang menghubungkan kejadian dengan `rx_delta`; belum membuktikan masalah hilang permanen. |
| Clock drift sekitar 25 ppm | Temuan lama yang diminta tetap dicatat; kondisi pengukuran dan log rinci perlu konfirmasi/pengulangan. |
| I2S cushion mendekati 0 | Temuan/risiko lama; harus diukur ulang pada profil stabil dan dibandingkan dengan `rx_delta` serta underrun/audio. |
| Batas FIFO USB ESP32-S3 | Endpoint 392 B dilaporkan gagal, 294 B pada profil stabil berfungsi. Hitungan FIFO mendukung hipotesis kapasitas, tetapi tanpa runtime DWC2 evidence penyebab belum terbukti. Jangan ubah ukuran paket/FIFO tanpa persetujuan. |
| `sof` dan `iso_incomplete` status line | Counter `sof` ada di kode (`main/main.c`: `sof_total`, `sof_interval`) dan dicetak di status line. Menurut laporan pengguna, nilai `sof` di status line belum dapat dipercaya; penyebabnya belum didiagnosis. `iso_incomplete` dicetak `na`. |
| Underrun recovery | Belum ada recovery ramp-to-silence lalu re-prefill yang tervalidasi. |
| Volume Android | Pengguna melaporkan sekitar −8 dB di maksimum pada PID `0x8104`; angka sekitar −15 dB berasal dari PID `0x8102`. Penyebab belum diketahui; jangan menyamakan perbedaan indikasi dengan kegagalan output. |
| NVS preset save | `save_preset` melakukan `nvs_set_blob` + `nvs_commit`; kemungkinan klik/drop saat playback belum diuji. |
| Rentang dokumentasi versus clamp | App meminta freq 20–20,000 Hz, gain ±12 dB, Q 0.3–10, preamp −18..+6, width 0..1.6, crossfeed 0..0.6. DSP coefficient clamp adalah freq 15..0.45×fs, gain ±15 dB, Q 0.2..15. CDC tidak memvalidasi rentang PEQ/stage; NaN juga tidak dibersihkan oleh `clampf`. |
| DSP timing/load | Hanya tersedia di `feature/dsp-smoothing` @ `9240558`; terbuild, belum dites perangkat. |
| Windows app | Terbuild, belum dites perangkat; graph dan UI preset masih belum ada. |

## j. Rencana berikutnya dan kriteria selesai

Prioritas produk diverifikasi dari arahan pengguna dan `PROGRESS.md`, 2026-12-06; kode stabil `main` @ `31f9676`.

1. Uji branch DSP `feature/dsp-smoothing` pada perangkat setelah build/flash disetujui; catat counter sebelum/sesudah dan pastikan tidak ada glitch/drop dalam skenario yang sama dengan baseline.
2. Selesaikan app Windows: grafik log 20 Hz–20 kHz dengan kurva band/gabungan dan highlight band; lalu preset list/load/save dengan konfirmasi overwrite. Kriteria tiap tahap: build/test lulus, respons cocok dengan `get_state`, dan test CDC hardware terdokumentasi.
3. DSP roadmap, sesuai urutan:
   1. Smoothing gain.
   2. Smoothing PEQ dengan crossfade dua rantai Direct Form II.
   3. Limiter dan peak telemetry lewat CDC.
   4. Mode bypass.
   5. Tes DSP di PC.
   6. Filter digital, ditunda.
4. Tambahkan underrun recovery (ramp ke senyap lalu re-prefill), setelah penyebab dan indikator underrun dapat diuji dengan aman.
5. Perbaikan OLED setelah kontrol PEQ melalui app Windows; jangan mengubah prioritas tanpa konfirmasi.
6. Untuk tiap langkah, gunakan branch sendiri, satu commit per perubahan kecil, dan tandai fitur terbuild versus teruji perangkat secara terpisah.

## k. Tes perangkat yang tertunda

Daftar ini terakhir diperiksa 2026-12-06 terhadap baseline `main` @ `31f9676` dan telemetry branch `feature/dsp-smoothing` @ `9240558`. Branch DSP/app belum diuji perangkat.

1. **Baseline stabil:** uji Windows shared/exclusive pada 44.1 dan 48 kHz, Android playback, pergantian rate, dan Mornye/Spotify. Catat firmware commit/PID, host/app/mode/sample rate, durasi, apakah terdengar glitch, dan log UART.
2. **DSP telemetry:** setelah flash branch DSP yang disetujui, rekam `dsp_avg_us`, `dsp_max_us`, `dsp_budget_us`, `dsp_load_max_permille`, `dsp_frames_max`, `rebuild_max_us`, `rx_delta`, dan `i2s_cushion_min_ms`. Lakukan saat idle, stream stabil, perubahan parameter yang memicu rebuild, kedua sample rate, dan workload terberat. Jangan hanya menyimpan maksimum tanpa interval/reset yang diketahui.
3. **FIFO/rate:** validasi 44.1/48 kHz, perhatikan `rx_delta` yang sesuai data masuk; jangan mencoba PID `0x8103`/paket 392 B sebagai pemakaian harian.
4. **App CDC:** jalankan app pada firmware `main` PID `0x8104`; verifikasi auto-detect/manual COM, initial state, perubahan satu band/stage/preamp, cabut kabel, dan reconnect. Jangan menilai fitur graph/preset sebelum diimplementasikan.
5. **NVS save:** hanya setelah app/firmware memiliki alur eksplisit; saat playback catat apakah ada klik/drop dan lakukan load/readback setelah save.

## l. Glosarium

Definisi diverifikasi dari source/dokumen `main` @ `31f9676`, 2026-12-06.

- **PEQ:** Parametric Equalizer; rangkaian filter biquad yang parameternya dapat diatur.
- **UAC2:** USB Audio Class 2, protokol audio USB yang digunakan perangkat.
- **CDC-ACM:** USB Communications Device Class / Abstract Control Model; interface serial virtual untuk command JSON.
- **DF II:** Direct Form II; bentuk biquad yang menyimpan dua state internal `w`, seperti recurrence esp-dsp yang dipakai firmware.
- **Cushion I2S:** estimasi waktu audio yang tersedia dalam ring/DMA I2S sebelum buffer habis; nilai diagnostik, bukan jaminan data fisik sudah keluar.
- **`rx_delta`:** byte USB OUT yang diterima selama interval status (umumnya 5 detik); bukan counter kumulatif. Nilai nol saat tidak streaming bisa normal.
- **`dsp_load_max_permille`:** rasio durasi pemrosesan terhadap budget blok per pemanggilan, dalam permille; 1000 berarti durasi sama dengan budget.

## m. Hal yang tidak boleh diubah tanpa persetujuan

Aturan ini berlaku untuk `main` @ `31f9676`, status 2026-12-06:

- Descriptor USB, interface/endpoint, VID/PID termasuk PID stabil `0x8104`.
- Ukuran paket audio, FIFO dan format/subslot USB.
- Timing/clocking I2S, DMA, atau jalur USB/UAC2/I2S.
- Format CDC JSON, command, field dan framing.
- Jangan menggabungkan `exp/uac2-96k` atau branch fitur ke `main` tanpa rencana validasi dan persetujuan.

Lihat [README.md](../README.md), [panduan agen](./README.md), [arsitektur](./ARCHITECTURE.md), [protokol](./PROTOCOL.md), [progress](./PROGRESS.md), dan [knowledge](./KNOWLEDGE.md) untuk detail yang dapat berubah.
