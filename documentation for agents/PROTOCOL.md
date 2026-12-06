# Spesifikasi Protokol USB CDC-ACM

Status protokol diverifikasi **2026-12-06** terhadap firmware `main` @ `31f96764e9cf75ef32f5bc2a08056b615111df00`: `main/cdc_protocol.c`, `main/cdc_protocol.h`, dan `main/main.c`. Format JSON CDC tidak berubah pada branch app maupun DSP.

## Transport dan framing

- Jalur kontrol adalah USB CDC-ACM pada USB native OTG ESP32-S3 (GPIO 19/20), bukan UART CH343.
- Host mengirim satu request JSON per baris, diakhiri `\n` atau `\r`. Firmware mengabaikan baris kosong. Respons adalah satu baris JSON kompak diakhiri `\n`.
- Buffer request adalah 512 byte termasuk terminator NUL. Firmware hanya menampung maksimal **511 byte** JSON per baris; byte tambahan sebelum terminator diabaikan.
- CDC virtual COM memakai USB bulk, sehingga nilai baud dari host bukan baud fisik dan bukan batas throughput USB. UART CH343 terpisah memakai 115200 baud untuk log/flash.
- Firmware tidak menggunakan request ID. App yang benar harus menunggu satu response sebelum mengirim request berikutnya.

## State lengkap

Request:

```json
{"cmd":"get_state"}
```

Response memuat sample rate aktif `sr`, `bits`, status stream, volume/mute efektif, preset aktif, preamp, stage, dan **15 objek** PEQ. Contoh bentuk satu band:

```json
{
  "ok": true,
  "sr": 48000,
  "bits": 24,
  "streaming": true,
  "vol_db": -6.0,
  "mute": 0,
  "preset": 0,
  "preset_name": "Flat",
  "preamp": 0.0,
  "stage": {"en": true, "width": 1.25, "crossfeed": 0.3},
  "peq": [
    {"b": 0, "t": 0, "f": 100, "g": 0, "q": 1, "en": false}
  ]
}
```

Array `peq` pada response nyata berisi seluruh indeks `b=0..14`; objek di atas hanya menunjukkan bentuk elemennya.

- `sr` berasal dari status sample-rate firmware, bukan konstanta app.
- Band keys: `b` indeks, `t` type, `f` frequency Hz, `g` gain dB, `q` Q, `en` enabled.
- `vol_db` adalah mean level efektif kiri/kanan setelah gain master dan per-channel digabungkan. `mute` 1 bila master mute atau kedua kanal mute; mute satu kanal tidak menjadikan `mute=1`.
- `streaming=true` hanya menunjukkan alternate setting audio aktif; tidak membuktikan bahwa paket OUT tiba atau audio terdengar. Gunakan `rx_delta` log firmware.
- Sesudah `load_preset`, firmware membalas state lengkap.

## Perintah dan respons

Semua request dikirim sebagai satu JSON line. Untuk ACK sederhana, response adalah `{"ok":true}`. Error berbentuk `{"ok":false,"err":"..."}`.

### `set_peq`

`band` wajib dan harus berada pada indeks 0–14; lima nilai lain optional di firmware, dan nilai yang tidak dikirim mempertahankan nilai saat ini. Aplikasi harus mengirim semua field agar nilai targetnya eksplisit:

```json
{"cmd":"set_peq","band":2,"type":0,"freq":120,"gain":3.5,"q":1.2,"en":true}
```

Response:

```json
{"ok":true}
```

### `set_preamp`

```json
{"cmd":"set_preamp","gain":-3.0}
```

ACK `{"ok":true}`; jika `gain` tidak numeric: `{"ok":false,"err":"missing_gain"}`.

### `set_stage`

```json
{"cmd":"set_stage","en":true,"width":1.25,"crossfeed":0.30}
```

Semua field `en`, `width`, `crossfeed` optional; yang tidak dikirim mempertahankan nilai lama. ACK `{"ok":true}`.

### `list_presets`

```json
{"cmd":"list_presets"}
```

Response contoh:

```json
{"ok":true,"active":0,"presets":[{"id":0,"name":"Flat"},{"id":1,"name":"Preset 1"}]}
```

Perangkat membangun daftar 10 slot, ID 0–9; contoh hanya menyingkat list.

### `load_preset`

```json
{"cmd":"load_preset","id":1}
```

Response state lengkap (`get_state`-shape) bila berhasil; `invalid_preset_id` atau `nvs_load_failed` bila gagal.

### `save_preset`

```json
{"cmd":"save_preset","id":1,"name":"Harman IEM"}
```

`name` optional; tanpa nama state DSP aktif disimpan. Response `{"ok":true}` bila berhasil, atau `invalid_preset_id` / `nvs_save_failed`. Operasi menggunakan `nvs_set_blob` lalu `nvs_commit`, yakni menulis NVS flash.

### `get_screen`

```json
{"cmd":"get_screen"}
```

Response berisi `ok` dan `fb`, yaitu framebuffer 1024 byte yang dikodekan sebagai 2048 karakter hex:

```json
{"ok":true,"fb":"<2048 karakter hex>"}
```

Jika alokasi gagal, error `oom`.

### `key`

```json
{"cmd":"key","k":1}
```

ACK `{"ok":true}` untuk `k` numeric, atau `missing_k`. Kode yang didokumentasikan UI: 1=UP, 2=DOWN, 3=OK, 4=BACK.

### `flip`

```json
{"cmd":"flip","m":0}
```

ACK `{"ok":true}` untuk `m` numeric, atau `missing_m`. Mode OLED yang didokumentasikan: 0=A1/C8, 1=A0/C0, 2=A1/C0, 3=A0/C8.

### Error umum

- JSON malformed: `invalid_json`
- Field `cmd` tidak ada/tidak string: `missing_cmd`
- Perintah tidak dikenal: `unknown_cmd`
- Indeks PEQ/preset salah: `invalid_band` / `invalid_preset_id`

## Rentang: dokumentasi vs firmware

| Nilai | Rentang input yang digunakan app/dokumen | Yang benar-benar dicek/clamp firmware |
|---|---:|---|
| Band index | Integer 0–14 | `cdc_protocol.c` memeriksa nilai numeric `valueint` 0–14, tetapi tidak menolak nilai pecahan secara eksplisit; app harus mengirim integer. |
| Filter type | 0=Peaking, 1=Low Shelf, 2=High Shelf, 3=Low Pass, 4=High Pass | Tidak ada validasi enum. Cast ke `uint8_t`; tipe tidak dikenal menghasilkan identitas di `calc_rbj_biquad`. |
| Frequency | 20–20,000 Hz | `cdc_protocol.c` tidak validasi; kalkulasi biquad clamp `15..0.45×fs`. |
| Gain PEQ | −12..+12 dB | Tidak divalidasi CDC; biquad clamp −15..+15 dB. Untuk peaking/shelf, `abs(gain)<0.05 dB` menghasilkan identitas. |
| Q | 0.3..10 | Tidak divalidasi CDC; biquad clamp 0.2..15. |
| Preamp | −18..+6 dB | Setter DSP clamp −18..+6 dB. |
| Stage width | 0..1.6 | Runtime DSP clamp 0..1.6. |
| Stage crossfeed | 0..0.6 | Runtime DSP clamp 0..0.6. |
| Preset id | Integer 0..9 | `valueint` diperiksa terhadap 10 slot; app harus mengirim integer. |

`calc_rbj_biquad` memulai dari koefisien identitas. Jika band disabled, `fs=0`, atau tipe tidak diketahui, fungsi kembali tanpa membentuk filter baru. Clamp membatasi nilai finite di luar rentang; `clampf` sendiri bukan pemeriksaan NaN. `set_peq` menyimpan angka input, response ACK tidak berisi nilai normalisasi, dan `get_state` mengembalikan preset target—bukan salinan koefisien runtime setelah clamp.

## Batas API yang diketahui

- Tidak ada perintah batch untuk memperbarui semua band secara atomik.
- Tidak ada revision ID atau request ID; satu request harus dipasangkan ke response berikutnya.
- ACK `set_peq` tidak menggemakan nilai yang disimpan/diclamp; app perlu membaca ulang `get_state` bila perlu rekonsiliasi.
- `cdc_protocol.c` tidak memvalidasi rentang frekuensi, gain, Q, tipe enum, preamp, atau stage; hanya beberapa field wajib/indeks yang dicek. Validasi rentang input dilakukan app.
- `list_presets` hanya memberi ID dan nama, bukan isi preset. `load_preset` mengembalikan state lengkap.
- Volume host tidak diubah oleh command JSON ini; volume/mute USB dikendalikan melalui UAC2 Feature Unit.
- `save_preset` menulis NVS flash; dampaknya terhadap audio saat streaming belum diukur.

## Hubungan dengan app

`feature/windows-app` @ `21277b7c8183fb35ae17b740342b52c15435132e` memakai CDC Virtual COM. Discovery otomatis WMI mensyaratkan VID/PID `303A:8104`; baud 115200 yang diberikan ke `System.IO.Ports` hanya nilai pembuka port virtual. Serial client melakukan satu request pada satu waktu, timeout 500 ms, satu retry, dan membuang input receive stale sebelum request/retry. Perubahan PEQ harus mengirim semua field `band,type,freq,gain,q,en`.
