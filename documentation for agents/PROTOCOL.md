# USB CDC-ACM Control Protocol Specification

Komunikasi antara **Desktop / Android App** dan **ESP32-S3** berjalan melalui interface **USB CDC-ACM** (Virtual COM Port di Windows/Mac/Linux, USB Serial OTG di Android) pada kabel USB yang sama dengan UAC Audio.

- **Format**: JSON per baris (`\n` terminated)
- **Baudrate**: Virtual (USB Bulk, tidak bergantung baudrate)
- Protokol kontrol CDC ini tidak berubah saat pemulihan firmware ke UAC 2.0.
- Status `"streaming": true` berarti alternate setting audio aktif; nilai itu sendiri tidak membuktikan bahwa paket audio diterima atau audio keluar dari DAC. Gunakan penghitung `rx_packets`/`rx_delta` pada log firmware untuk memeriksa penerimaan paket.

Perubahan atau regresi firmware harus dipulihkan dari checkpoint Git, bukan dengan menulis ulang kode versi lama. Jika repository/checkpoint Git belum tersedia, hentikan rollback dan minta persetujuan pengguna. Lihat [README.md](./README.md).

---

## Commands (Host → ESP32-S3)

### 1. Get Full State
```json
{"cmd":"get_state"}
```
**Response:**
```json
{
  "ok": true,
  "sr": 96000,
  "bits": 24,
  "streaming": true,
  "vol_db": -6.0,
  "mute": 0,
  "preset": 0,
  "preset_name": "Flat",
  "preamp": 0.0,
  "stage": {"en": true, "width": 1.25, "crossfeed": 0.30},
  "peq": [
    {"b":0,"t":0,"f":31,"g":0.0,"q":1.41,"en":true}
  ]
}
```

- `vol_db` adalah rata-rata dB efektif kanal kiri/kanan setelah volume master dan volume kanal dijumlahkan; nilai UAC memakai satuan 1/256 dB dan dibatasi senyap pada -90 dB.
- `mute` bernilai `1` bila master mute aktif atau kedua kanal dimute; mute satu kanal saja tidak berarti seluruh keluaran senyap.

### 2. Set Single PEQ Band
- `band`: `0..14`
- `type`: `0=Peaking, 1=LowShelf, 2=HighShelf, 3=LowPass, 4=HighPass`
- `freq`: `20.0 .. 20000.0` Hz
- `gain`: `-12.0 .. +12.0` dB
- `q`: `0.3 .. 10.0`
- `en`: `true | false`
```json
{"cmd":"set_peq","band":2,"type":0,"freq":120,"gain":3.5,"q":1.2,"en":true}
```

### 3. Set Preamp
```json
{"cmd":"set_preamp","gain":-3.0}
```

### 4. Set Soundstage DSP
- `en`: `true | false`
- `width`: `0.0 .. 1.6` (`1.0` = normal, `>1.0` = wide, `<1.0` = narrow)
- `crossfeed`: `0.0 .. 0.6` (`0.0` = off, `0.25-0.35` = natural headphone stage)
```json
{"cmd":"set_stage","en":true,"width":1.25,"crossfeed":0.30}
```

### 5. Load / Save Preset (Flash NVS)
```json
{"cmd":"load_preset","id":1}
{"cmd":"save_preset","id":1,"name":"Harman IEM"}
```
