# Project Progress & Roadmap

## Current Status Snapshot (2026-11-29)

The current working diagnostic firmware is **UAC2, stereo PCM 16-bit/48 kHz, adaptive isochronous OUT without feedback**, with a 32-bit I2S/DSP path. It was built and flashed to COM5 with hash verification. Keep this as the recovery baseline; do not replace it with the older feedback or UAC1 experiments.

### Confirmed
- **Android system mixer:** During Instagram playback, `alt=1`, `streaming=1`, `sr=48000`; `rx_delta=960000` bytes per 5 seconds (=192,000 B/s, exactly stereo 48 kHz PCM16), and `rx_packets` increases by about 5,000 per 5 seconds. Short `alt=0` transitions occur when playback changes/stops, then streaming resumes. The current firmware therefore does not require exclusive mode on every host.
- **Windows WASAPI exclusive:** Playback through the DAC works. The host selects audio interface 1 alt 1 and sends isochronous OUT data on endpoint `0x01`; firmware receives the expected data rate.
- **Windows inbox driver:** Device Manager screenshot shows Provider `Microsoft Corporation`, Digital Signer `Microsoft Windows`, Microsoft-supplied catalog, and `usbaudio2.sys`. No vendor driver installation is required. “Driver-free” here means plug-and-play with the inbox class driver; Windows always uses a driver.
- **Windows shared attempt (Media Player):** The same FLAC plays in exclusive mode but Media Player shared mode reports `0xC00D36B4`. Its USB capture reads the 211-byte configuration descriptor and completes the inspected UAC control queries, but never selects audio interface 1 alt 1 and sends no isochronous OUT data. The DAC cannot produce audio from a stream the host never starts.
- **Paired USB captures:** `usbpcap/wasapi shared.pcapng` contains only the CDC interface 3 alt 0 selection for the target device; no audio alt 1 and no endpoint `0x01` isochronous transfers. `usbpcap/usbexclusice .pcapng` shows interface 1 alt 1 and 3,510 isochronous URB records on endpoint `0x01`; an inspected completion reports 10 packets and `iso_error_count=0`. Audio transfer begins about 4.304 seconds into that capture. The captures include USB audio payload; do not publish them.
- **Windows audio format snapshot:** `IAudioClient::GetMixFormat` for the registered DAC endpoint returned WAVEFORMATEXTENSIBLE stereo 48 kHz, 32-bit IEEE float. This is the Windows shared-engine mix format, not the USB wire format; the USB profile remains PCM16/48 kHz. A separate snapshot showed Console and Multimedia default endpoints set to Realtek. The user reports selecting PCM5102A for playback, so that snapshot does not establish how a specific app was routed at capture time.
- **Windows system output:** The user reports no sound through PCM5102A in shared mode; SnowSky Melody is reserved for Discord I/O. There is no separate USBPcap capture of the system-output attempt yet.

### Interpretation and Next Steps
- The driver-free installation goal is met: Windows binds the Microsoft UAC2 class driver. The remaining goal is reliable Windows shared-mode playback, not installing a different driver.
- Android mixer playback and Windows exclusive playback show the firmware/DAC path can work. Windows shared captures fail before audio streaming begins. This localizes the known failure to host-side shared endpoint startup/format negotiation or Windows-specific descriptor compatibility; evidence does **not** yet identify which one.
- Microsoft’s USB Audio 2.0 driver documentation lists Type-I PCM and adaptive OUT support. The current descriptor advertises PCM16/48 kHz adaptive OUT, so lack of an explicit feedback endpoint alone is not evidence of a defect.
- Preserve the current firmware. Do not change DSP/I2S code, switch back to UAC1, or alter feedback/descriptor fields speculatively. Next, verify Windows routing while the DAC is connected and capture a system-output attempt; if that attempt still never selects alt 1, compare the exact descriptor/control negotiation against Windows requirements, then test one justified firmware change at a time.

## User-Confirmed Product Goals (2026-11-29)

These are product targets, separate from the current 16-bit/48 kHz diagnostic profile.

1. **USB audio range:** support at least 16-bit/44.1 kHz and up to 24-bit/96 kHz. Planned common rates are 44.1, 48, 88.2, and 96 kHz; verify every advertised format on target hosts.
2. **15-band PEQ:** exactly four user-adjustable controls per band: filter type, frequency, Q value, and gain. Do not expose a separate per-band enable toggle as a fifth control without asking the user.
3. **Easy app control:** provide a straightforward companion app for adjusting the PEQ and DSP settings.
4. **Mini OLED UX:** improve the current small OLED interface later; it is not ahead of audio compatibility or app control.
5. **Gaming mode (lowest priority):** use the PCM5102A `FLT` pin, selecting GND or 3.3 V. Confirm the module pinout/electrical levels and an available GPIO before implementation.

## Phase 1: Project Setup & USB Audio + I2S Passthrough — ✅ Playback Verified (DSP/UI Validation Pending)
- [x] Project ESP-IDF v6.1 dibuat di `e:\vibe code\esp32 high performance dac`
- [x] Komponen terpasang: `espressif/tinyusb (0.19.0~3)` & `espressif/esp-dsp (1.8.2)`
- [ ] USB Composite Descriptor: experimental UAC 2.0 Stereo 16-bit / 48 kHz adaptive OUT + CDC-ACM; DSP/I2S path remains 32-bit
- [ ] UAC 1.0 migration deferred: TinyUSB in this project only has a built-in UAC 2.0 device driver
- [x] Driver I2S (`driver/i2s_std.h`) untuk PCM5102A (`GPIO 12, 13, 14`)
- [x] Dual-core task layout (Core 0 USB/CDC, Core 1 Audio)
- [x] Verifikasi playback profil tes 16-bit/48kHz pada perangkat host; suara terdengar dan paket USB diterima
- [x] Verifikasi playback Windows dalam WASAPI exclusive mode
- [ ] Verifikasi playback Windows dalam shared mode dan validasi DSP/UI end-to-end

### Status Validasi Hardware (2026-11-28)
- Firmware UAC2 dipulihkan, berhasil dibuild, dan di-flash ke COM5 dengan verifikasi hash.
- Orientasi OLED yang diuji pengguna adalah `A1/C8`; konfigurasi tersebut tetap digunakan.
- Tes Android dengan profil UAC2 sementara 48 kHz menunjukkan host berulang kali memilih `alt=1`, lalu kembali ke `alt=0` setelah beberapa milidetik hingga sekitar 2 detik. Tidak ada perubahan clock dan `rx_packets`/`rx_delta` tetap nol. Pembatasan sample rate saja tidak menyelesaikan kegagalan start stream.
- Log feedback mengikuti sample rate setelah interface dibuka kembali; hipotesis feedback stale bukan penjelasan yang cukup.
- Firmware eksperimental explicit feedback Full-Speed 10.14/3-byte sebelumnya berhasil dibuild dan di-flash ke COM5; TinyUSB mengubah nilai internal 16.16 ke 10.14 dan descriptor feedback memakai ukuran 3 byte. Hasil uji Android tetap menunjukkan `rx_packets=0`.
- Profil tes baru 48 kHz/16-bit adaptive OUT tanpa feedback berhasil dibuild dan di-flash ke COM5; esptool memverifikasi hash data. Boot normal teramati, DSP dan I2S 32-bit berjalan @48 kHz, serta OLED terinisialisasi. Log awal menunjukkan `rx_packets=0` sebelum pengujian playback Android/PC; beberapa `I2C software timeout` muncul setelah inisialisasi OLED dan perlu dikonfirmasi secara fisik. Konversi 16-bit USB ke Q31 mempertahankan jalur DSP/I2S 32-bit, dan OLED menampilkan kedalaman bit yang sesuai.
- Hasil playback terbaru mengonfirmasi suara keluar dan endpoint menerima data: `streaming=1`, penghitung bertambah sekitar 1.000 paket/detik, dan `rx_delta=960000 bytes` per 5 detik (192.000 B/s, sesuai 48 kHz × stereo × 16-bit). Setelah pemilihan `alt=1`, stream berjalan stabil selama cuplikan log. Ini adalah profil pertama yang terkonfirmasi menghasilkan audio; jangan menggantinya sebelum checkpoint dan pengujian pembanding.
- Tes Windows dengan profil yang sama belum memulai stream: DAC dipilih sebagai output, tetapi pemutar gagal dengan `failed to initialize audio driver WASAPI`; log hanya menunjukkan `alt=0`, `streaming=0`, dan `rx_packets=0`. Ini berbeda dari kasus ketika stream aktif tetapi paket tidak sampai; WASAPI belum berhasil membuka alternate setting streaming. Belum diketahui apakah penyebabnya mode WASAPI, format yang diminta pemutar, atau kompatibilitas endpoint.
- Analisis `usbpcap/usbpcap1.pcapng`: Windows berhasil membaca descriptor perangkat `303A:8100`, configuration descriptor 211 byte, dan string interface terbaru `PCM5102A 16bit/48kHz Test`; `SET_CONFIGURATION 1` berhasil. Windows meminta rentang clock dan menerima satu rentang 48 kHz, serta membaca kontrol mute/volume. Satu-satunya `SET_INTERFACE` yang terekam adalah interface 3 alt 0 (CDC data); tidak ada permintaan alt 1 pada interface audio 1 dan tidak ada transfer isochronous audio. Jadi kegagalan Windows terjadi sebelum stream/audio packet dimulai, bukan paket yang hilang setelah diterima host. Belum dapat dibedakan apakah aplikasi WASAPI meminta format/mode yang tidak didukung atau driver Windows tidak membuka alternate setting.
- Tes WASAPI exclusive di Mornye berhasil: log menunjukkan Windows memilih alt 1 dan menerima sekitar 192.000 B/s (`rx_delta=960000` tiap 5 detik), dengan audio berjalan. Media Player juga sudah dicoba dalam shared mode dan gagal dengan `0xC00D36B4` saat DAC terhubung; file FLAC yang sama dapat diputar lewat DAC dalam exclusive mode. Capture shared yang cocok tidak menunjukkan audio interface alt 1 atau transfer audio. Ini cukup untuk menghentikan tes file/aplikasi berulang dan memfokuskan diagnosis pada pembukaan shared endpoint/negosiasi format Windows; belum cukup untuk menentukan apakah akar masalah berada pada mix format, endpoint Windows, driver class, atau interaksi descriptor.
- Riset dokumentasi: driver UAC2 bawaan Windows mendukung Type-I PCM 8–32 bit serta endpoint isochronous adaptive OUT; asynchronous OUT memerlukan explicit feedback. Maka profil adaptive 16-bit/48 kHz tanpa feedback bukan, dengan sendirinya, alasan untuk mewajibkan WASAPI exclusive. Kandidat repositori ESP32-S3 lain melaporkan playback shared+exclusive 48 kHz/PCM16 dengan asynchronous OUT + explicit feedback, tetapi PR masih Draft/HOLD, shared-mode exactness belum lulus, dan repository tidak menyatakan lisensi; sumbernya hanya referensi, tidak disalin.
- Batas bukti shared-mode: percobaan Mornye dan Media Player sama-sama gagal sebelum audio interface `alt=1`; capture pembanding menunjukkan hanya exclusive yang memulai transfer audio. Bunyi sistem Windows yang terdengar dari laptop bukan tes DAC yang valid. Pemeriksaan Core Audio kini menunjukkan default output Console/Multimedia adalah Realtek, jadi tes sistem belum dapat dianggap diarahkan ke DAC dalam konfigurasi saat ini. Langkah berikutnya adalah memastikan DAC benar-benar menjadi output sistem dan menguji ulang sambil memantau log; tahan perubahan firmware sampai rute dan penyebabnya terlokalisasi.
- Analisis capture berpasangan 2026-11-29 (`usbpcap/wasapi shared.pcapng` dan `usbpcap/usbexclusice .pcapng`): kedua sesi membaca configuration descriptor 211 byte; shared capture juga melakukan query kontrol UAC (GET_RANGE/GET_CUR dan SET_CUR), dan query yang diperiksa dibalas tanpa status gagal yang tampak. Pada shared capture, satu-satunya pemilihan interface adalah interface 3 alt 0 (CDC); tidak ada pemilihan audio interface 1 alt 1 dan tidak ada transfer isochronous OUT endpoint `0x01`. Pada exclusive capture, host memilih interface 1 alt 1, kemudian mengirim transfer isochronous OUT endpoint `0x01`; terdapat 3.510 record URB isochronous. Contoh completion (frame 289) melaporkan 10 paket dan `iso_error_count=0`. Data audio pertama tampak sekitar 4,304 detik setelah awal capture. Ini mengonfirmasi perbedaan terjadi sebelum audio stream dimulai pada percobaan shared, bukan setelah DAC menerima paket. Capture saja belum membuktikan apakah penolakannya berasal dari aplikasi, Windows Audio Engine/shared mix-format, atau interaksi driver-endpoint; jangan ubah descriptor/firmware berdasarkan hasil ini saja.
- Follow-up pengujian pengguna: selain Mornye dan Media Player, output sistem Windows juga dilaporkan tidak dapat memakai DAC dalam shared mode. Ini memperkuat dugaan masalah endpoint/shared-mode Windows yang lebih umum, bukan bug pada satu pemutar. Capture `wasapi shared.pcapng` berasal dari Media Player; kegagalan output sistem belum memiliki capture tersendiri. Bunyi sistem yang sebelumnya terdengar melalui speaker laptop adalah tes yang salah rute dan tidak dihitung sebagai playback DAC.
- Pemeriksaan read-only Windows Core Audio 2026-11-29: `IAudioClient::GetMixFormat` pada endpoint DAC mengembalikan WAVEFORMATEXTENSIBLE stereo 48 kHz, 32-bit float (subformat IEEE float; format mix shared Windows, bukan format USB PCM yang dikirim ke DAC). Default endpoint untuk role Console dan Multimedia saat pemeriksaan adalah Speakers (Realtek), bukan DAC. Karena itu, sebelum memakai hasil system audio sebagai bukti, set output sistem secara eksplisit ke DAC dan verifikasi rute tersebut. Mix rate 48 kHz cocok dengan kemampuan USB yang diiklankan; 32-bit float adalah format internal mix dan bukan bukti descriptor harus diubah.
- Hasil Android dengan system mixer (non-exclusive) pada firmware feedback 10.14/3-byte: forced pause yang muncul pada mode exclusive tidak terlihat, tetapi audio tetap tidak terdengar. `rx_packets`/`rx_delta` tetap nol; log masih menunjukkan transisi `alt=1` ke `alt=0` berulang.
- Verifikasi Android mixer 2026-11-29 saat pengguna menggulir Instagram: log menunjukkan `alt=1`, `streaming=1`, `sr=48000`, dan `rx_delta=960000` byte per 5 detik secara berulang (192.000 B/s, tepat untuk stereo 48 kHz/16-bit); `rx_packets` bertambah sekitar 5.000 per 5 detik. Beberapa `alt=0` singkat diikuti `alt=1` dan aliran normal kembali, konsisten dengan playback Instagram yang berhenti/memulai stream saat konten berganti. Ini memverifikasi USB audio dari mixer Android tanpa exclusive dan membuktikan firmware tidak wajib exclusive secara universal. Masalah Windows shared tetap spesifik Windows dan belum terisolasi.
- Driver Windows diverifikasi lewat screenshot Device Manager 2026-11-29: Provider `Microsoft Corporation`, Digital Signer `Microsoft Windows`, Catalog `Microsoft Windows supplied`, dengan `usbaudio2.sys` pada daftar driver files. Jadi perangkat sudah memakai driver kelas UAC2 bawaan dan tidak memerlukan driver vendor/manual install. Sasaran tersisa adalah shared-mode streaming Windows; capture shared menunjukkan Windows belum memilih audio alt 1.
- Perubahan feedback belum membuat paket audio diterima. Ini mempersempit masalah ke aliran isochronous OUT/negosiasi host, tetapi tanpa capture USB belum membuktikan apakah Android mengirim paket OUT ke endpoint `0x01`.
- Profil 48 kHz/feedback 10.14 adalah firmware tes yang sebelumnya dijalankan; setelah diagnosis, evaluasi kembali profil multi-rate dan kompatibilitas Windows.
- Profil tes di atas terinspirasi pola adaptive OUT 48 kHz/16-bit dari contoh TinyUSB dan proyek Cardputer USB speaker; tidak ada kode pihak ketiga yang disalin. Playback terbukti bekerja pada satu host, tetapi kompatibilitas Windows belum berhasil dan perlu didiagnosis sebelum mengejar profil produk.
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
- [ ] WebSerial / Desktop App (easy control: 15-band PEQ with only Filter/Frequency/Q/Gain, Soundstage, Presets)
- [ ] Android App (USB OTG Serial controller)
