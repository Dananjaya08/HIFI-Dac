# Project Progress & Roadmap

## Phase 1: Project Setup & USB Audio + I2S Passthrough — ⚠️ Build OK, Hardware Test Pending
- [x] Project ESP-IDF v6.1 dibuat di `e:\vibe code\esp32 high performance dac`
- [x] Komponen terpasang: `espressif/tinyusb (0.19.0~3)` & `espressif/esp-dsp (1.8.2)`
- [x] USB Composite Descriptor: UAC 2.0 Stereo 24-bit (44.1 / 48 / 88.2 / 96 kHz) + Async Feedback + CDC-ACM
- [ ] UAC 1.0 migration deferred: TinyUSB in this project only has a built-in UAC 2.0 device driver
- [x] Driver I2S (`driver/i2s_std.h`) untuk PCM5102A (`GPIO 12, 13, 14`)
- [x] Dual-core task layout (Core 0 USB/CDC, Core 1 Audio)
- [ ] Verifikasi enumerasi USB dan playback 24-bit/96kHz di PC & Android

### Status Validasi Hardware (2026-11-28)
- Source dan firmware telah dipulihkan ke jalur UAC2; build berhasil dan image berhasil di-flash ke COM5, dengan verifikasi hash.
- Setelah flash, belum ada log boot atau konfirmasi pengguna yang membuktikan OLED tidak freeze dan USB kembali terdeteksi. Status pemulihan hardware masih **belum terverifikasi**.
- Orientasi OLED yang diuji pengguna adalah `A1/C8`; konfigurasi tersebut tetap digunakan.
- Sebelum percobaan UAC1, host melaporkan streaming aktif tetapi `rx_packets=0`/`rx_delta=0`; tidak ada audio yang terdengar. Akar masalah audio belum terselesaikan.
- Tes Android terbaru menunjukkan permintaan clock mengubah I2S antara 96 kHz dan 44.1 kHz berulang, sementara status yang tercetak `streaming=0` dan RX tetap nol. Ini menunjukkan negosiasi clock sedang dicoba, tetapi belum membuktikan interface audio masuk ke alternate setting streaming. Belum diketahui apakah alt setting sempat aktif di antara log status berkala.
- Firmware diberi log diagnostik pada callback UAC2 `SET_CUR` clock dan pemilihan/penutupan interface audio; build berhasil dan telah di-flash ke COM5 pada 2026-11-28.
- Tes Android terbaru membuktikan host memilih alternate setting `alt=1` sesaat, tetapi berulang kali menutupnya (`alt=0`) dan mencoba lagi. Clock juga bolak-balik 44.1/96 kHz; selama log yang dikirim, `rx_packets=0` dan `rx_delta=0` tetap. Jadi Android mencoba membuka stream, tetapi firmware belum melihat completion paket audio OUT; rate fallback bukan bukti data audio masuk.
- Urutan beberapa percobaan adalah `alt=1` lalu `SET_CUR` sample rate. TinyUSB menginisialisasi parameter feedback saat alternate setting dibuka; karena itu parameter dapat memakai rate lama bila host mengubah clock sesudahnya. Firmware diagnostik sekarang mencatat rate saat feedback disiapkan untuk mengonfirmasi hipotesis ini; belum ada perubahan perilaku feedback.
- Implementasi custom UAC1 pernah menyebabkan device tidak terdeteksi dan UI membeku. UAC1 tetap ditunda; jangan mengaktifkan kembali implementasi tersebut tanpa desain dan validasi terpisah.

### Aturan Pemulihan
- Gunakan Git untuk memulihkan file dari checkpoint/commit stabil; jangan menulis ulang kode lama secara manual.
- Repository ini awalnya belum terdeteksi sebagai Git repository. Atas persetujuan pengguna, Git telah diinisialisasi pada 2026-11-28 dan baseline commit awal sedang disiapkan; mulai sekarang checkpoint tersebut dapat dipakai sebagai titik pemulihan.
- Lihat [README.md](./README.md) untuk aturan lengkap; setelah build/flash tetap verifikasi hardware sebelum menyatakan masalah selesai.

## Phase 2: Core 1 DSP Engine & Flash Presets — ✅ Compiled (Hardware Test Pending)
- [x] Implementasi `dsp_engine.c` (15-band RBJ PEQ + `esp-dsp` SIMD, M-S Width, Crossfeed, Preamp + Soft Limiter)
- [x] Implementasi `preset_nvs.c` (10 slot preset di NVS Flash + 5 preset bawaan)
- [x] Integrasi JSON command parser penuh (`cdc_protocol.c` + `espressif/cjson`) di `cdc_control_task`
- [x] Build sukses (`esp32s3_usb_dac.bin` 287 KB)

## Phase 3: Hardware UI (OLED I2C + 4 Tombol) — ✅ Compiled (Hardware Test Pending)
- [x] Driver I2C OLED SSD1306/SSD1315 (`oled_ui.c`, 128×64 @ `GPIO 8/9`, 400 kHz)
- [x] Driver 4 tombol (`GPIO 4, 5, 6, 7`) dengan debounce & navigasi menu
- [x] Halaman Home (Sample Rate/Bit, Status Play/Idle, Volume, Preset, Soundstage) + Menu (Preset, Soundstage, Preamp, 15-Band PEQ, Save Flash)
- [x] Build sukses (`esp32s3_usb_dac.bin` 313 KB)

## Phase 4: Companion Apps (Desktop & Android) — ⏳ Pending
- [ ] WebSerial / Desktop App (grafik kurva 15-band PEQ, Soundstage slider, Preset manager)
- [ ] Android App (USB OTG Serial controller)
