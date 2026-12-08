# Sproutly
# Sensor Kelembaban Tanah Interaktif Berbasis ESP32

Sistem pemantau kelembaban tanah interaktif berbasis **ESP32-C3** yang menampilkan ekspresi karakter animasi pada layar **OLED SH1106 1.3"**, dilengkapi kontrol sentuh fisik, kalibrasi mandiri tanpa unggah ulang kode, serta **Dashboard Web Lokal (Wi-Fi Access Point)** yang dapat diakses langsung melalui smartphone tanpa koneksi internet.

---

## ✨ Fitur Utama

* **Ekspresi Karakter Interaktif (OLED 128×64):** Menampilkan animasi GIF ekspresif berbasis `PROGMEM` (*Happy*, *Cry*, *Angry*, dan *Sleepy*) sesuai kondisi kelembaban tanah.
* **Pemrosesan Sinyal  (EMA & Histerisis):**
  * **Exponential Moving Average (EMA, $\alpha = 0,15$ atau yang diinginkan):** Meredam *noise* dan lonjakan sinyal analog ADC 12-bit dan sensor secara *real-time*.
  * **Histerisis ($\pm 4\%$):** Mencegah layar berkedip atau berganti ekspresi berulang kali saat nilai kelembaban berada di garis ambang batas.
* **Manajemen Daya & Layar Adaptif (*Non-Blocking State Machine*):**
  * Memutar animasi sebanyak 3 kali saat status berubah, lalu beralih ke mode statis untuk menghemat beban bus I2C .
  * Otomatis memasuki **Mode Redup/Tidur** setelah 15 detik tanpa aktivitas untuk menghemat daya dan mencegah *burn-in* pada layar OLED.
* **Kontrol Tombol Sentuh (1 Tombol Multifungsi):**
  * **Klik Singkat:** Membangunkan layar dari mode tidur atau membuka layar **Info Detail** (profil tanaman, persentase, nilai EMA/Raw ADC, rentang kalibrasi, dan IP lokal).
  * **Tekan Lama ($\ge 1,5$ detik):** Masuk ke **Menu Kalibrasi Mandiri 2 Tahap** (*Linear Reggresion*) yang tersimpan permanen di memori flash internal.
* **Dashboard Web Lokal Offline (`192.168.4.1`):**
  * ESP32-C3 memancarkan jaringan Wi-Fi sendiri (`Sproutly-ESP32C3`) tanpa memerlukan router maupun kuota internet.
  * Dilengkapi *gauge* kelembaban *real-time*, grafik riwayat 60 titik terakhir berbasis HTML5, pemilih preset jenis tanaman (*Tanaman Hias Umum*, *Kaktus/Sukulen*, *Monstera/Calathea*, *Sayuran/Herbal*, dan *Kustom*), serta tombol  jarak jauh.

---

## 🛠️ Kebutuhan Perangkat Keras (*Hardware*)

* **Mikrokontroler:** ESP32-C3 (Dev Module / SuperMini)
* **Sensor Kelembaban:** Capacitive Soil Moisture Sensor v1.2 (3.3V)
* **Layar:** OLED 1.3" I2C SH1106 (128×64 piksel)
* **Input:** Modul Tombol Sentuh Kapasitif (TTP223)

### Pemetaan Pin (*Wiring*)

| Komponen | Pin Komponen | Pin ESP32-C3 | Keterangan |
| :--- | :--- | :--- | :--- |
| **Sensor Moisture** | `VCC` | `3V3` | Suplai daya 3.3V |
| | `GND` | `GND` | Ground |
| | `AOUT` | `GPIO0` | Input Analog |
| **OLED SH1106** | `VCC` | `3V3` | Suplai daya 3.3V |
| | `GND` | `GND` | Ground |
| | `SDA` | `GPIO5` | Jalur Data I2C |
| | `SCL` | `GPIO6` | Jalur Clock I2C  |
| **Tombol Touch** | `VCC` | `3V3` | Suplai daya 3.3V |
| | `GND` | `GND` | Ground |
| | `SIG / I/O` | `GPIO3` | Input Digital (`INPUT_PULLDOWN`) |

---

## 💻 Kebutuhan Perangkat Lunak (*Software*)

1. **Arduino IDE** (dengan board **ESP32** terpasang, pilih board `ESP32C3 Dev Module`).
2. **Library Eksternal** (install melalui *Library Manager*):
   * `U8g2` by *oliver*
3. **Library Bawaan ESP32:**
   * `WiFi.h`, `WebServer.h`, `Wire.h`, `Preferences.h`

### Struktur Folder Proyek

Pastikan seluruh file aset animasi diletakkan di dalam satu folder yang sama dengan file sketsa utama:

```text
Sproutly-ESP32C3/
├── data/
├   └── index.html  # Web
├── MAIN.ino        # Kode utama
├── happy.h         # Array hex animasi kondisi ideal
├── cry.h           # Array hex animasi kondisi kering
├── angry.h         # Array hex animasi kondisi terlalu basah
└── sleepy.h        # Array hex bitmap animasi mode tidur/redup

```

## Animasi
Seluruh animasi gif pada proyek ini didapatkan dari repository [huykhoong/esp32_dasai_mochi_clone_and_how_to](https://github.com/huykhoong/esp32_dasai_mochi_clone_and_how_to) dan [Gif2Cpp](https://huykhong.com/IOT/gif2cpp/).

Credit to @huykhong

### Animasi Custom
Apabila ingin menggunakan animasi custom, buat *Hex Array* untuk proyek ini menggunakan **Gif2Cpp** kemudian sesuaikan animasi dalam kode utama.

