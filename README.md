# ESP32 OLED Web – Teks Animasi + Upload/Play `.mgif`

Proyek IoT sederhana untuk **ESP32 + OLED SSD1306 128×64 (I²C)** dengan **UI web**.  
Fitur utama:
- Tampilkan **teks** ke OLED dengan efek: `instant`, `type`, `bounce`, `glitch`, `letters`, `words`.
- **Unggah, putar, hentikan, dan hapus** animasi berformat **`.mgif`** (monokrom 1-bit, 128×64).
- **Non‑blocking loop** → server web tetap responsif saat animasi berjalan.
- **mDNS**: akses cepat lewat `http://esp32-oled.local` (opsional).

> Catatan: **`.mgif` ≠ `.gif`**. OLED tidak mendekode GIF asli. Kita konversi GIF ke `.mgif` (raw buffer 1-bit + delay per frame) di PC, lalu ESP32 memutar frame‑nya langsung.

---

## 1) Perangkat Keras

- Board: **ESP32 DevKit** (atau setara)
- Layar: **OLED 128×64, driver SSD1306, I²C (alamat 0x3C)**
- Koneksi (default di sketch):
  - **SDA → GPIO 21**
  - **SCL → GPIO 22**
  - **VCC → 3V3**
  - **GND → GND**

> Modul OLED I²C umumnya sudah punya pull‑up resistor, jadi cukup sambung seperti di atas.

---

## 2) Perangkat Lunak & Library

- **Arduino IDE** + **ESP32 board package** (disarankan 3.0.x)
- Library (via *Library Manager*):
  - `Adafruit GFX Library`
  - `Adafruit SSD1306`
- Termasuk dari core ESP32:
  - `WiFi.h`, `WebServer.h`, `ESPmDNS.h`
  - `LittleFS.h`

**Partition Scheme:** pilih skema yang menyediakan ruang FS (mis. *Default 4MB with spiffs*). LittleFS memakai partisi “spiffs” di ESP32 core.

---

## 3) Menyiapkan Sketch

1. Buka file `.ino` proyek ini di Arduino IDE.
2. Ubah kredensial Wi‑Fi pada bagian berikut:
   ```cpp
   const char* WIFI_SSID = "SSID_KAMU";
   const char* WIFI_PASS = "PASSWORD_KAMU";
   ```
3. Upload ke ESP32, buka **Serial Monitor** (115200) untuk melihat **IP** (atau gunakan mDNS `esp32-oled.local`).

Jika ESP32 gagal konek ke Wi‑Fi dalam 10 detik, ia akan membuat **Access Point** `ESP32-OLED` (password `12345678`).

---

## 4) Menggunakan UI Web

Buka browser ke `http://<IP-ESP32>/`.

### a) Teks ke OLED
- Ketik pesan → pilih **Effect** → atur **Step delay (ms)** → **Show Text**.
- Efek tersedia:
  - **instant**: tampil seketika
  - **type**: mesin tik (huruf demi huruf, non‑blocking)
  - **bounce**: teks “memantul” singkat
  - **glitch**: efek glitch (geser scanline + invert flicker) lalu pulih
  - **letters**: huruf demi huruf “pop” (tanpa word‑wrap)
  - **words**: kata demi kata “pop” (tanpa word‑wrap)
- Tombol **Clear** akan menghapus layar dan menghentikan animasi/GIF.

### b) Upload & Play `.mgif`
- Klik **Upload** untuk mengunggah berkas `.mgif`.
- Daftar file muncul di **GIFs on device**:
  - **Play**: memutar file itu
  - **Delete**: menghapus file dari flash (dengan konfirmasi)
- **Stop** menghentikan pemutaran GIF saat ini.

> Memulai **Show Text** otomatis **menghentikan GIF** yang sedang diputar (supaya teks tidak tertimpa).

---

## 5) Format Berkas `.mgif` (Monochrome GIF)

Struktur biner **little‑endian**:

```
"MGIF1"                 (5 byte magic)
uint16 width            (harus 128)
uint16 height           (harus 64)
uint16 frames           (≥ 1)
repeat for each frame:
  uint8  frameData[1024]     // buffer SSD1306: 128 × (64/8)
  uint16 delay_ms            // 20..2000 ms
```

Ukuran kira‑kira: `frames × 1024 + header`. Contoh 60 frame ≈ 60 KB.

---

## 6) Konversi `.gif` → `.mgif` (di PC)

Siapkan Python + Pillow, lalu jalankan:

```bash
pip install pillow
python gif2mgif.py input.gif output.mgif
```

**`gif2mgif.py`** (salin ke file dengan nama yang sama):

```python
# gif2mgif.py — convert GIF to monochrome MGIF for SSD1306 128x64
from PIL import Image, ImageSequence
import sys, struct
W,H=128,64
MAGIC=b'MGIF1'
def frame_to_buf(img):
    img = img.convert('L').resize((W,H)).convert('1')  # dither ke 1-bit
    b = bytearray(W*(H//8))
    for page in range(H//8):
        for x in range(W):
            byte=0
            for bit in range(8):
                y=page*8+bit
                if img.getpixel((x,y))==255: byte|=(1<<bit)
            b[page*W+x]=byte
    return bytes(b)

if len(sys.argv)<3:
    print("Usage: python gif2mgif.py in.gif out.mgif"); sys.exit(1)
im = Image.open(sys.argv[1])
frames, delays = [], []
for fr in ImageSequence.Iterator(im):
    frames.append(fr.copy())
    delays.append(int(fr.info.get('duration',80)))   # ms

with open(sys.argv[2],'wb') as f:
    f.write(MAGIC)
    f.write(struct.pack('<HHH', W, H, len(frames)))
    for fr,d in zip(frames,delays):
        f.write(frame_to_buf(fr))
        f.write(struct.pack('<H', max(20, min(2000, d))))
print("Wrote", sys.argv[2], "frames:", len(frames))
```

> Tips hasil lebih baik: mulai dari GIF 1‑bit atau grayscale, kontras tinggi, ukuran 128×64 atau proporsional.

---

## 7) Endpoints HTTP (kalau mau akses via script)

| Endpoint           | Method | Query/Input        | Fungsi                                  |
|--------------------|--------|--------------------|-----------------------------------------|
| `/`                | GET    | –                  | Halaman UI                              |
| `/set`             | GET    | `text, delay, effect` | Tampilkan teks + efek                |
| `/clear`           | ANY    | –                  | Hapus layar & hentikan anim/GIF         |
| `/text`            | GET    | –                  | Ambil teks terakhir                     |
| `/list`            | GET    | –                  | JSON daftar `.mgif` di LittleFS         |
| `/upload`          | POST   | multipart/form-data | Unggah `.mgif`                         |
| `/play`            | GET    | `path`             | Putar `.mgif` tertentu                  |
| `/stop`            | ANY    | –                  | Hentikan pemutaran `.mgif`              |
| `/delete`          | POST   | `path`             | Hapus `.mgif`                           |

Contoh panggilan cepat (PowerShell/curl):
```bash
curl "http://<ip-esp>/set?text=Halo%20Dunia&delay=120&effect=type"
curl -F "file=@my.mgif" "http://<ip-esp>/upload"
curl "http://<ip-esp>/play?path=/my.mgif"
curl -X POST "http://<ip-esp>/delete?path=/my.mgif"
```

---

## 8) Troubleshooting

- **Layar kosong / alamat I²C salah** → pastikan alamat `0x3C` benar, kabel SDA/SCL tidak tertukar, dan modul mendapat 3V3.
- **Tidak bisa upload `.mgif`** → cek Partitions (ada ruang FS), koneksi Wi‑Fi stabil, file `.mgif` valid (header `"MGIF1"`, ukuran frame tepat 1024).
- **GIF tampil aneh** → sumber GIF terlalu gelap/warna kompleks → perbesar kontras sebelum konversi.
- **Web tidak respons** saat animasi → pastikan Anda memakai sketch ini (loop non‑blocking). Tekan **Stop** atau **Clear** bila perlu.
- **Nama file bermasalah** → hindari spasi/karakter khusus. (UI sudah encode, tapi lebih aman gunakan huruf/angka/underscore.)
- **mDNS tidak jalan** → akses lewat alamat IP (lihat Serial Monitor).

---

## 9) Keamanan

Proyek demo ini **tanpa autentikasi**. Untuk jaringan terbuka atau publik, tambahkan proteksi (basic auth, token, atau batasi akses AP/SSID).

---

## 10) Lisensi

Lisensi bebas digunakan untuk keperluan belajar dan proyek pribadi. Sertakan atribusi ke Adafruit (library) dan Python Pillow untuk tool konversi.

---

## 11) Kredit

- **Adafruit GFX / SSD1306** untuk rendering OLED
- **Pillow** (Python) untuk pemrosesan GIF/IMG
- Komunitas ESP32 yang menginspirasi desain non‑blocking server
