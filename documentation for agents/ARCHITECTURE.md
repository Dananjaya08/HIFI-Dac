# Arsitektur Firmware, DSP, dan App Windows

Terakhir diverifikasi **2026-12-06**. Firmware stabil: `main` @ `31f96764e9cf75ef32f5bc2a08056b615111df00`. Race-safe DSP dan telemetri lanjutan: `feature/dsp-smoothing` @ `9240558f211a155c56daa7fc0d1ed9b4d0aabc27`. App Windows: `feature/windows-app` @ `21277b7c8183fb35ae17b740342b52c15435132e`.

## 1. Task dan ownership

| Core | Task | Tanggung jawab |
|---|---|---|
| Core 0 | `usb_dev` | Jalankan task TinyUSB untuk UAC2 + CDC-ACM. |
| Core 0 | `cdc_ctrl` | Terima baris JSON CDC dan panggil `cdc_protocol_handle_line`. |
| Core 0 | `audio_status` | Snapshot counter dan cetak satu status line setiap 5 detik di luar task audio. |
| Core 0 | `ui_task` | Render OLED dan baca/debounce tombol. |
| Core 1 | `audio_dsp` | Ambil data USB, konversi PCM24, DSP, tulis audio ke I2S. |

Buffer audio dan state biquad ditempatkan di SRAM internal menurut desain firmware. USB native OTG GPIO 19/20 membawa UAC2+CDC; UART0 melalui CH343 GPIO 43/44 adalah jalur log/flash yang berbeda.

## 2. Signal path

```text
USB UAC2 OUT (packed stereo PCM24, 3 byte per sample)
  -> little-endian PCM24 menjadi left-justified int32/Q31
  -> float L/R + preamp
  -> 15 biquad PEQ per kanal (RBJ, esp-dsp)
  -> soundstage Mid/Side + crossfeed
  -> gain kanal L/R + soft limiter
  -> int32 stereo slot I2S 32-bit
  -> I2S DMA -> PCM5102A
```

PID stabil `0x8104` memakai adaptive isochronous OUT, 44.1/48 kHz, tanpa feedback, endpoint max 294 byte, dan USB software OUT FIFO 32 paket = 9,408 byte. Ukuran DMA I2S adalah 8 descriptor × 256 stereo frame. Detail wire protocol di [PROTOCOL.md](./PROTOCOL.md); temuan kapasitas FIFO ada di [KNOWLEDGE.md](./KNOWLEDGE.md).

## 3. Konfigurasi DSP dan konkurensi

### Stabil `main` (`31f9676`)

Source pada `main/dsp_engine.c` branch `main` memakai `volatile active_sample_rate` dan `sr_dirty` yang dibaca task audio, sementara setter menulisnya dari task lain. Konfigurasi preset juga belum memiliki snapshot `portMUX`/nomor versi seperti yang kemudian ditambahkan di branch smoothing. Karena itu, race-safe handoff **belum ada di firmware `main`**.

### Pengembangan DSP (`feature/dsp-smoothing`, `9240558`)

Commit `24d06a0` dan `6083bcf` membuat mekanisme berikut di `main/dsp_engine.c`:

1. `pending_cfg` dilindungi `pending_cfg_mux`; penulis (CDC/UI/preset) menyalin/menulis struktur dalam critical section singkat.
2. Setiap update target menaikkan `pending_cfg_version`. Sample rate `active_sample_rate` dan `sr_dirty` memakai **mux yang sama** agar handoff rate tidak hilang/terbaca parsial.
3. `dsp_engine_process_i32` di task audio menyalin konfigurasi dan nomor versi ke `config_snapshot` di dalam lock, lalu keluar dari critical section.
4. `rebuild_runtime_coeffs` berjalan setelah lock dilepas. Audio task membandingkan `pending_cfg_version` dengan `applied_cfg_version`; perubahan sample rate mengatur reset state filter seperti implementasi asal.
5. Tidak ada mutex blocking untuk audio task. Algoritma dan urutan penerapan parameter tidak diubah oleh commit race-safety.

Model ini membuat snapshot konfigurasi lengkap dan race-safe, tetapi **belum melakukan smoothing**. Pengukuran DSP juga masih terbatas pada call timing dan tidak membuktikan tidak adanya audible clicks.

## 4. Telemetri waktu dan beban DSP

Telemetri berikut hanya ada pada `feature/dsp-smoothing` (`9240558`), bukan `main`. Implementasinya di `dsp_engine_process_i32`, struct/getter di `dsp_engine.h`, dan pencetakan di `audio_status_task` dalam `main.c`.

`esp_cpu_get_cycle_count()` mengukur waktu dinding untuk satu pemanggilan penuh; konversi menggunakan frekuensi CPU aktual dari `esp_clk_cpu_freq()`. Interval mencakup critical section dan interupsi yang terjadi selama pengukuran, sehingga `dsp_max_us` adalah **batas atas**, bukan waktu instruksi DSP murni. Subinterval `rebuild_runtime_coeffs` diukur terpisah.

Status line mencetak field lama dan baru:

| Field | Arti / batasan |
|---|---|
| `dsp_avg_us` | EMA durasi seluruh pemanggilan; akumulator internal resolusi 1/16 µs, output dibulatkan turun ke integer µs. |
| `dsp_max_us` | Durasi maksimum call dalam interval status. |
| `dsp_budget_us` | Budget integer µs dari `last_frames / sample_rate` pada pemanggilan terakhir; bukan budget dari blok terlama. |
| `rebuild_max_us` | Durasi maksimum satu `rebuild_runtime_coeffs` dalam interval. |
| `dsp_load_max_permille` | Nilai maksimum `elapsed_us × 1000 / budget_us`, dihitung per call dengan aritmetika 64-bit. Jika budget 0, load call tersebut 0. 1000 permille = 100% budget frame call. |
| `dsp_frames_max` | `num_frames` dari pemanggilan yang menghasilkan `dsp_max_us`. |
| `last_frames`, `rebuild_count` | Field getter internal; tidak dicetak pada status line saat ini. |

`audio_status_task` memanggil getter dengan reset maksimum setiap 5 detik; average, budget terakhir dan total rebuild tidak di-reset. `dsp_max_us` membandingkan pemanggilan dengan ukuran berbeda secara waktu, sementara `dsp_load_max_permille` menormalkan terhadap budget per pemanggilan. Perbandingan masih beresolusi integer mikrodetik; bukan instrumen audio atau analisis real-time worst-case tanpa gangguan.

Format ekor status:

```text
dsp_avg_us=<...> dsp_max_us=<...> dsp_budget_us=<...> rebuild_max_us=<...> dsp_load_max_permille=<...> dsp_frames_max=<...>
```

Saat membaca log perangkat, `rx_delta` dan cushion I2S juga perlu dicatat. Metrik tersebut tidak otomatis membuktikan audio tanpa klik.

## 5. Filter biquad dan rencana transisi

`calc_rbj_biquad` di firmware menghitung koefisien RBJ dan melakukan clamp pada frequency `15..0.45×fs`, gain `-15..+15 dB`, Q `0.2..15`. Tipe tidak dikenal menghasilkan koefisien identitas. `dsps_biquad_f32` menerima dua state `w[0..1]`; implementasi ANSI `dsps_biquad_f32_ansi` di esp-dsp menghitung intermediate `d0 = x - a1*w0 - a2*w1`, lalu output dari `d0,w0,w1`, bentuk Direct Form II. Mengubah koefisien mendadak berisiko menghasilkan transien dengan state filter lama.

Rencana yang disetujui untuk smoothing PEQ adalah crossfade dua rantai filter (state lama dan baru dipertahankan terpisah), bukan interpolasi koefisien biquad secara langsung. Implementasi crossfade belum dikerjakan. `clampf` menahan nilai finite di luar rentang; fungsi tersebut tidak men-sanitize NaN (perbandingan NaN selalu false), jadi jangan mengklaim bahwa clamp sendiri mencegah NaN.

## 6. Arsitektur app Windows

App pada `feature/windows-app` (`21277b7`) berada di `windows-app/`, WPF/.NET 8 dan MVVM (`CommunityToolkit.Mvvm`). UI terhubung melalui project terpisah `HifiDac.Control`:

```text
WPF MainViewModel
  -> CdcSerialClient (serialisasi request + coalescer + retry)
  -> SerialPortLineTransport (System.IO.Ports, line framing)
  -> CDC-ACM Virtual COM -> firmware cdc_control_task

SerialPortCatalog -> Win32_PnPEntity (WMI) + manual COM fallback
```

- WMI query memeriksa `PNPDeviceID` untuk `VID_303A&PID_8104`; nomor port diambil dari properti `Name` dengan pola `\((COM\d+)\)`. `DeviceID` bukan nama COM. Port tanpa COM di `Name` diabaikan. Manual fallback memakai daftar `SerialPort.GetPortNames()`.
- Serial port diinisialisasi `DtrEnable=true`; baud diatur 115200 oleh `System.IO.Ports`, tetapi CDC-ACM native USB adalah virtual COM dan baud bukan framing USB.
- `CdcSerialClient` melindungi request lewat satu `SemaphoreSlim`: hanya satu request berjalan pada satu waktu. Response timeout 500 ms, satu retry, lalu tandai terputus. Sebelum transaksi, transport membuang data receive lama; baris yang terlambat setelah timeout dibuang.
- `CdcUpdateCoalescer` menyimpan nilai terbaru per band/preamp/stage, tidak mengantrekan nilai yang tidak berubah terhadap state seed/last sent, dan update loop menerapkan jarak minimal 40 ms antar kiriman.
- Event connection/error dari worker serial di-marshalkan ke Dispatcher UI di `MainViewModel`.
- UI punya pilihan port, tabel 15 band, preamp, stage, dan `sr` dari `get_state`. Grafik frekuensi dan UI preset belum ada. Protokol layer mempunyai request preset, tetapi belum ada kontrol UI preset.
- Build terakhir yang tercatat: Release sukses, 0 warning, 17 tes unit lulus. Belum dites pada DAC.

## 7. Preset NVS

`preset_nvs.c` mengelola 10 slot NVS. `save_preset` memanggil `nvs_set_blob` lalu `nvs_commit`, sehingga benar-benar menulis flash. Durasi operasi flash dan dampaknya pada stream belum diukur; sebagai risiko, uji apakah penyimpanan saat playback menimbulkan klik/drop sebelum menjadikannya alur rutin.

## 8. Batas anggaran CPU

Dokumentasi lama pernah memperkirakan total load `<25%` pada 96 kHz dan memberikan estimasi persen per tahap. Angka tersebut bukan hasil pengukuran terverifikasi dan **tidak berlaku sebagai bukti performa**. Profil stabil `main` hanya 44.1/48 kHz; `exp/uac2-96k` mendukung 44.1/48/88.2 kHz, sedangkan 96 kHz adalah target produk yang ditunda dan belum diimplementasikan. Untuk pengembangan DSP, gunakan `dsp_load_max_permille` dan ukuran blok di `dsp_frames_max`, lalu uji pada perangkat dengan logging status. Belum ada hasil perangkat pada branch DSP yang dapat mendukung klaim headroom CPU.

## Referensi

- [PROTOCOL.md](./PROTOCOL.md) — framing dan command CDC.
- [PROGRESS.md](./PROGRESS.md) — riwayat perangkat serta snapshot roadmap.
- [KNOWLEDGE.md](./KNOWLEDGE.md) — FIFO, host capture, keputusan dan bukti historis.
- [HANDOVER.md](./HANDOVER.md) — branch, pemulihan, risiko dan rencana tes.
