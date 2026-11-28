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
- Firmware UAC2 dipulihkan, berhasil dibuild, dan di-flash ke COM5 dengan verifikasi hash.
- Orientasi OLED yang diuji pengguna adalah `A1/C8`; konfigurasi tersebut tetap digunakan.
- Tes Android dengan profil UAC2 sementara 48 kHz menunjukkan host berulang kali memilih `alt=1`, lalu kembali ke `alt=0` setelah beberapa milidetik hingga sekitar 2 detik. Tidak ada perubahan clock dan `rx_packets`/`rx_delta` tetap nol. Pembatasan sample rate saja tidak menyelesaikan kegagalan start stream.
- Log feedback mengikuti sample rate setelah interface dibuka kembali; hipotesis feedback stale bukan penjelasan yang cukup.
- Firmware eksperimental explicit feedback Full-Speed 10.14/3-byte telah berhasil dibuild dan di-flash ke COM5; TinyUSB mengubah nilai internal 16.16 ke 10.14 dan descriptor feedback memakai ukuran 3 byte. Profil sample rate tetap dibatasi sementara ke 48 kHz.
- Hasil Android dengan system mixer (non-exclusive) pada firmware feedback 10.14/3-byte: forced pause yang muncul pada mode exclusive tidak terlihat, tetapi audio tetap tidak terdengar. `rx_packets`/`rx_delta` tetap nol; log masih menunjukkan transisi `alt=1` ke `alt=0` berulang.
- Perubahan feedback belum membuat paket audio diterima. Ini mempersempit masalah ke aliran isochronous OUT/negosiasi host, tetapi tanpa capture USB belum membuktikan apakah Android mengirim paket OUT ke endpoint `0x01`.
- Profil 48 kHz dan feedback 10.14 saat ini adalah firmware tes sementara; setelah diagnosis, evaluasi kembali profil multi-rate dan kompatibilitas Windows.
- Sebelum percobaan UAC1, host melaporkan streaming aktif tetapi `rx_packets=0`/`rx_delta=0`; tidak ada audio yang terdengar. Akar masalah audio belum terselesaikan.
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
