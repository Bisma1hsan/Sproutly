#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <Preferences.h>

#include "happy.h"
#include "angry.h"
#include "cry.h"
#include "sleepy.h"

// WIFI ACCESS POINT
const char* AP_SSID = "Sproutly";
const char* AP_PASS = "12345678"; // Minimal 8 karakter
WebServer server(80);

// PIN
const int OLED_SDA     = 5;
const int OLED_SCL     = 6;
const int MOISTURE_PIN = 0; 
const int TOUCH_PIN    = 3;

// PARAMETER
Preferences preferences;
int nilaiKering = 3000;
int nilaiBasah  = 700;
const uint16_t JUMLAH_LOOP_ANIMASI = 3;

const float EMA_ALPHA = 0.08;
float emaMoisture = 0.0;

// BATAS KELEMBABAN
int batasKeringMasuk  = 28;
int batasKeringKeluar = 32;
int batasBasahMasuk   = 77;
int batasBasahKeluar  = 73;
String namaTanaman    = "Tanaman Umum";

const unsigned long TIMEOUT_REDUP = 15000; 
const uint8_t CONTRAST_NORMAL     = 255;   // (0-255)
const uint8_t CONTRAST_REDUP      = 1;     

const unsigned long TIMEOUT_INFO = 20000;


U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

// STATE
enum EkspresiState { STATE_HAPPY, STATE_ANGRY, STATE_CRY, STATE_TIDUR };
enum LayarMode { 
  MODE_ANIMASI, 
  MODE_STATIS, 
  MODE_REDUP,
  MODE_INFO, 
  MODE_KALIBRASI_KERING, 
  MODE_KALIBRASI_BASAH 
};

EkspresiState ekspresiSaatIni      = STATE_HAPPY;
EkspresiState ekspresiSebelumnya   = STATE_HAPPY;
EkspresiState ekspresiSebelumTidur = STATE_HAPPY;
LayarMode modeLayar                = MODE_ANIMASI;

uint8_t frameSaatIni             = 0;
uint16_t hitunganLoop            = 0;
unsigned long waktuFrameTerakhir = 0;
unsigned long waktuMulaiStatis   = 0;
unsigned long waktuMulaiInfo   = 0;
bool statisSudahDikirim         = false;

uint8_t kecerahanRedup           = CONTRAST_NORMAL;
bool sudahAnimasiTidur           = false;

int rawMoisture = 0;
int persenMoisture = 0;
unsigned long waktuBacaSensorTerakhir = 0;

bool statusSentuhSebelumnya = LOW;
unsigned long waktuMulaiTekan = 0;
bool longPressSudahDipicu = false;
const unsigned long DURASI_LONG_PRESS = 2000;

// SIMPAN & TERAPKAN PROFIL TANAMAN
void aturProfilTanaman(String nama, int minLembab, int maxLembab, bool simpanNVS = true) {
  namaTanaman       = nama;
  batasKeringMasuk  = constrain(minLembab, 5, 85);
  batasKeringKeluar = batasKeringMasuk + 4;
  batasBasahMasuk   = constrain(maxLembab, batasKeringKeluar + 5, 95);
  batasBasahKeluar  = batasBasahMasuk - 4;

  if (simpanNVS) {
    preferences.begin("kalibrasi", false);
    preferences.putString("tanaman", namaTanaman);
    preferences.putInt("minLembab", batasKeringMasuk);
    preferences.putInt("maxLembab", batasBasahMasuk);
    preferences.end();
  }
}

// STATE CHECKER
EkspresiState evalState(int persen, EkspresiState stateSekarang) {
  if (stateSekarang == STATE_CRY) {
    if (persen > batasBasahMasuk) return STATE_ANGRY;
    if (persen >= batasKeringKeluar) return STATE_HAPPY;
    return STATE_CRY;
  } 
  else if (stateSekarang == STATE_ANGRY) {
    if (persen < batasKeringMasuk) return STATE_CRY;
    if (persen <= batasBasahKeluar) return STATE_HAPPY;
    return STATE_ANGRY;
  } 
  else { 
    if (persen < batasKeringMasuk) return STATE_CRY;
    if (persen > batasBasahMasuk)  return STATE_ANGRY;
    return STATE_HAPPY;
  }
}

void bangunkanLayar() {
  kecerahanRedup = CONTRAST_NORMAL;
  u8g2.setContrast(CONTRAST_NORMAL);
  
  if (ekspresiSaatIni == STATE_TIDUR) {
    ekspresiSaatIni = evalState(persenMoisture, ekspresiSebelumTidur);
    ekspresiSebelumnya = ekspresiSaatIni;
  }
}

void masukModeAnimasi() {
  Serial.println("Masuk Mode Animasi");
  bangunkanLayar();
  frameSaatIni = 0;
  hitunganLoop = 0;
  waktuFrameTerakhir = millis();
  modeLayar = MODE_ANIMASI;
}

void masukModeStatis() {
  Serial.println("Masuk Mode Statis");
  bangunkanLayar();
  waktuMulaiStatis = millis();
  statisSudahDikirim = false;
  modeLayar = MODE_STATIS;
}

void masukModeRedup() {
  Serial.println("Masuk Mode Redup");
  ekspresiSebelumTidur = ekspresiSaatIni;
  ekspresiSaatIni = STATE_TIDUR;
  ekspresiSebelumnya = ekspresiSaatIni;
  
  frameSaatIni = 0;
  kecerahanRedup = CONTRAST_NORMAL;
  sudahAnimasiTidur = false;
  waktuFrameTerakhir = millis();
  modeLayar = MODE_REDUP;
}

// AVERAGE
int bacaSensorStabil(int jumlahSampel = 15) {
  long total = 0;
  for (int i = 0; i < jumlahSampel; i++) {
    total += analogRead(MOISTURE_PIN);
    delay(5);
  }
  return total / jumlahSampel;
}

// MENGGAMBAR 1 FRAME GIF
void drawGIFFrame(const AnimatedGIF* gif, uint8_t frame) {
  if (frame >= gif->frame_count) frame = 0;
  
  u8g2.clearBuffer();
  for (uint16_t y = 0; y < gif->height; y++) {
    for (uint16_t x = 0; x < gif->width; x++) {
      uint16_t byteIndex = y * (((gif->width + 7) / 8)) + (x / 8);
      uint8_t  bitIndex  = 7 - (x % 8);
      if (gif->frames[frame][byteIndex] & (1 << bitIndex)) {
        u8g2.drawPixel(x, y);
      }
    }
  }
  u8g2.sendBuffer();
}

const AnimatedGIF* getCurrentGIF() {
  switch (ekspresiSaatIni) {
    case STATE_HAPPY: return &happy_gif;
    case STATE_ANGRY: return &angry_gif;
    case STATE_CRY:   return &cry_gif;
    case STATE_TIDUR: return &sleepy_gif;
    default:          return &happy_gif;
  }
}

// INFO SENSOR, TANAMAN & JARINGAN
void tampilkanInfoSensor() {
  u8g2.clearBuffer();

  u8g2.setFont(u8g2_font_5x7_tr);
  char bufHeader[32];
  sprintf(bufHeader, "%s (%d-%d%%)", namaTanaman.c_str(), batasKeringMasuk, batasBasahMasuk);
  u8g2.drawStr(6, 9, bufHeader);
  u8g2.drawLine(6, 12, 122, 12);

  char bufPersen[24];
  char bufRaw[24];
  char bufKal[24];
  char bufNet[32];
  sprintf(bufPersen, "Lembab : %d%%", persenMoisture);
  sprintf(bufRaw,    "EMA/Raw: %d / %d", (int)emaMoisture, rawMoisture);
  sprintf(bufKal,    "Kal    : %d - %d", nilaiKering, nilaiBasah);
  sprintf(bufNet,    "AP:%s (%d HP)", WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum());

  u8g2.setFont(u8g2_font_ncenB10_tr);
  u8g2.drawStr(8, 27, bufPersen);
  u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.drawStr(8, 39, bufRaw);
  u8g2.drawStr(8, 50, bufKal);
  u8g2.drawStr(8, 61, bufNet);

  u8g2.sendBuffer();
}


// MENU KALIBRASI
void tampilkanLayarKalibrasi(const char* judul, const char* instruksi) {
  int bacaSekarang = analogRead(MOISTURE_PIN);
  char bufNilai[24];
  sprintf(bufNilai, "Nilai Live: %d", bacaSekarang);

  u8g2.clearBuffer();
  u8g2.drawFrame(0, 0, 128, 64);

  u8g2.setFont(u8g2_font_ncenB08_tr);
  u8g2.drawStr(8, 15, judul);
  u8g2.drawLine(6, 18, 122, 18);

  u8g2.drawStr(8, 32, instruksi);
  
  u8g2.setFont(u8g2_font_ncenB10_tr);
  u8g2.drawStr(8, 48, bufNilai);

  u8g2.setFont(u8g2_font_5x7_tr);
  u8g2.drawStr(8, 60, "Klik 1x u/ simpan nilai");

  u8g2.sendBuffer();
}

void tampilkanPesanTersimpan() {
  u8g2.clearBuffer();
  u8g2.drawFrame(0, 0, 128, 64);
  u8g2.setFont(u8g2_font_ncenB10_tr);
  u8g2.drawStr(14, 30, "KALIBRASI");
  u8g2.drawStr(14, 46, "TERSIMPAN!");
  u8g2.sendBuffer();
  delay(1000);
}

// TOMBOL
void prosesTombol(unsigned long sekarang, bool remote = false) {
  bool statusSentuh = digitalRead(TOUCH_PIN);

  if (statusSentuh == HIGH && statusSentuhSebelumnya == LOW) {
    waktuMulaiTekan = sekarang;
    longPressSudahDipicu = false;
  }

  if (statusSentuh == HIGH && !longPressSudahDipicu) {
    if (sekarang - waktuMulaiTekan >= DURASI_LONG_PRESS) {
      longPressSudahDipicu = true;
      bangunkanLayar();
      modeLayar = MODE_KALIBRASI_KERING;
    }
  }

  if (remote || (statusSentuh == LOW && statusSentuhSebelumnya == HIGH)) {
    unsigned long durasiTekan = sekarang - waktuMulaiTekan;

    if (remote || (!longPressSudahDipicu && durasiTekan > 70)) {
      if (modeLayar == MODE_STATIS || modeLayar == MODE_REDUP) {
        masukModeAnimasi();
      } 
      else if (modeLayar == MODE_ANIMASI) {
        Serial.println("Terpencet masuk ANIMASI -> INFO");
        bangunkanLayar();
        modeLayar = MODE_INFO;
        waktuMulaiInfo = millis();
      } 
      else if (modeLayar == MODE_INFO) {
        Serial.println("Terpencet INFO -> Animasi");
        masukModeAnimasi();
      }
      else if (modeLayar == MODE_KALIBRASI_KERING && !remote) {
        nilaiKering = bacaSensorStabil();
        modeLayar = MODE_KALIBRASI_BASAH;
      }
      else if (modeLayar == MODE_KALIBRASI_BASAH && !remote) {
        nilaiBasah = bacaSensorStabil();
        
        preferences.begin("kalibrasi", false);
        preferences.putInt("kering", nilaiKering);
        preferences.putInt("basah", nilaiBasah);
        preferences.end();

        emaMoisture = bacaSensorStabil();
        persenMoisture = constrain(map((int)emaMoisture, nilaiKering, nilaiBasah, 0, 100), 0, 100);
        ekspresiSaatIni = evalState(persenMoisture, STATE_HAPPY);
        ekspresiSebelumnya = ekspresiSaatIni;

        tampilkanPesanTersimpan();
        masukModeAnimasi();
      }
    }
  }

  statusSentuhSebelumnya = statusSentuh;
}

// WEB SERVER HANDLER (LOKAL KE HP)
void handleData() {
  String statusTeks = "Segar (Happy)";
  if (ekspresiSaatIni == STATE_CRY) statusTeks = "Kering (Haus!)";
  else if (ekspresiSaatIni == STATE_ANGRY) statusTeks = "Terlalu Basah!";
  else if (ekspresiSaatIni == STATE_TIDUR) {
    statusTeks = "Segar (Happy)";
    if (ekspresiSebelumTidur == STATE_CRY) statusTeks = "Kering (Haus!)";
    else if (ekspresiSebelumTidur == STATE_ANGRY) statusTeks = "Terlalu Basah!";
  }

  String json = "{";
  json += "\"persen\":" + String(persenMoisture) + ",";
  json += "\"ema\":" + String((int)emaMoisture) + ",";
  json += "\"raw\":" + String(rawMoisture) + ",";
  json += "\"kering\":" + String(nilaiKering) + ",";
  json += "\"basah\":" + String(nilaiBasah) + ",";
  json += "\"minBatas\":" + String(batasKeringMasuk) + ",";
  json += "\"maxBatas\":" + String(batasBasahMasuk) + ",";
  json += "\"tanaman\":\"" + namaTanaman + "\",";
  json += "\"status\":\"" + statusTeks + "\"";
  json += "}";

  server.send(200, "application/json", json);
}

void handleKontrol() {
  if (server.hasArg("aksi")) {
    String aksi = server.arg("aksi");
    if (aksi == "set_tanaman") {
      String nama = server.hasArg("nama") ? server.arg("nama") : "Kustom";
      int minVal  = server.hasArg("min") ? server.arg("min").toInt() : 28;
      int maxVal  = server.hasArg("max") ? server.arg("max").toInt() : 77;
      
      aturProfilTanaman(nama, minVal, maxVal, true);
      ekspresiSaatIni = evalState(persenMoisture, STATE_HAPPY);
      ekspresiSebelumnya = ekspresiSaatIni;
      masukModeAnimasi();
    } else if (aksi == "bangun") {
      prosesTombol(0, true);
    }
  }
  server.send(200, "text/plain", "OK");
}

void handleRoot() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="id">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>SmartPlant ESP32-C3</title>
  <style>
    body { font-family: system-ui, sans-serif; background: #121212; color: #f5f5f5; margin: 0; padding: 14px; text-align: center; }
    .card { background: #1e1e1e; max-width: 400px; margin: auto; padding: 18px; border-radius: 16px; box-shadow: 0 4px 12px rgba(0,0,0,0.4); }
    h2 { margin: 0 0 4px 0; font-size: 18px; color: #a5d6a7; }
    .sub-plant { font-size: 13px; color: #81c784; margin-bottom: 6px; font-weight: 600; }
    .gauge { font-size: 48px; font-weight: bold; color: #4caf50; margin: 4px 0; }
    .status { display: inline-block; padding: 4px 14px; border-radius: 20px; background: #2c2c2c; font-size: 13px; font-weight: 600; margin-bottom: 12px; }
    .box { background: #161616; border: 1px solid #2e2e2e; border-radius: 12px; padding: 12px; margin-bottom: 12px; text-align: left; }
    .box-title { font-size: 12px; color: #999; margin-bottom: 8px; display: flex; justify-content: space-between; font-weight: 600; }
    canvas { width: 100%; height: 115px; display: block; }
    select, input[type=range] { width: 100%; margin: 6px 0; }
    select { padding: 10px; border-radius: 8px; background: #252525; color: #fff; border: 1px solid #3a3a3a; font-size: 14px; }
    .slider-row { display: flex; justify-content: space-between; font-size: 12px; color: #ccc; margin-top: 6px; }
    .meta { font-size: 12px; color: #aaa; margin-bottom: 12px; line-height: 1.5; }
    button { width: 100%; padding: 11px; margin: 4px 0; border: none; border-radius: 10px; font-size: 14px; font-weight: 600; cursor: pointer; background: #2196f3; color: #fff; }
    button:active { opacity: 0.8; }
    .row { display: flex; gap: 8px; }
    .btn-save { background: #43a047; margin-top: 8px; }
    .btn-warn { background: #ef6c00; font-size: 13px; }
  </style>
</head>
<body>
  <div class="card">
    <h2>Sproutly Dashboard</h2>
    <div class="sub-plant" id="lblTanaman">Tanaman Umum (28% - 77%)</div>
    <div class="gauge" id="persen">--%</div>
    <div class="status" id="status">Memuat...</div>

    <div class="box">
      <div class="box-title">
        <span>Riwayat Kelembaban</span>
        <span id="range">Zona Ideal</span>
      </div>
      <canvas id="grafik" width="340" height="115"></canvas>
    </div>

    <div class="box">
      <div class="box-title"><span>Profil Jenis Tanaman & Target</span></div>
      <select id="pilihTanaman" onchange="pilihPreset()">
        <option value="Tanaman Umum|28|77">Tanaman Hias Umum (28% - 77%)</option>
        <option value="Kaktus/Sukulen|12|45">Kaktus & Sukulen (12% - 45%)</option>
        <option value="Monstera/Calathea|40|82">Monstera & Calathea (40% - 82%)</option>
        <option value="Sayuran/Herbal|50|88">Sayuran & Herbal (50% - 88%)</option>
        <option value="Kustom|28|77">Kustom (Atur Manual)</option>
      </select>
      <div class="slider-row">
        <span>Batas Kering : <strong id="valMin">28%</strong></span>
      </div>
      <input type="range" id="slMin" min="5" max="80" value="28" oninput="geserSlider()">
      <div class="slider-row">
        <span>Batas Basah : <strong id="valMax">77%</strong></span>
      </div>
      <input type="range" id="slMax" min="15" max="95" value="77" oninput="geserSlider()">
      <button class="btn-save" onclick="simpanTanaman()">Terapkan & Simpan Profil</button>
    </div>

    <div class="meta">
      EMA / Raw ADC: <strong id="adc">-</strong><br>
      Kalibrasi Sensor (0% - 100%): <strong id="kal">-</strong>
    </div>
    <button onclick="aksi('bangun')">Ganti Mode Layar</button>
  </div>

  <script>
    const riwayat = [], maxTitik = 600;
    let batasMin = 28, batasMax = 77, inisialisasiSelesai = false;
    const canvas = document.getElementById('grafik'), ctx = canvas.getContext('2d');

    function pilihPreset() {
      const val = document.getElementById('pilihTanaman').value.split('|');
      if (val[0] !== 'Kustom') {
        document.getElementById('slMin').value = val[1];
        document.getElementById('slMax').value = val[2];
        document.getElementById('valMin').innerText = val[1] + '%';
        document.getElementById('valMax').innerText = val[2] + '%';
      }
    }

    function geserSlider() {
      let mn = parseInt(document.getElementById('slMin').value);
      let mx = parseInt(document.getElementById('slMax').value);
      if (mx <= mn + 5) { mx = mn + 5; document.getElementById('slMax').value = mx; }
      document.getElementById('valMin').innerText = mn + '%';
      document.getElementById('valMax').innerText = mx + '%';
      document.getElementById('pilihTanaman').value = 'Kustom|28|77';
    }

    function simpanTanaman() {
      const sel = document.getElementById('pilihTanaman');
      const nama = sel.options[sel.selectedIndex].value.split('|')[0];
      const mn = document.getElementById('slMin').value;
      const mx = document.getElementById('slMax').value;
      fetch('/kontrol?aksi=set_tanaman&nama=' + encodeURIComponent(nama) + '&min=' + mn + '&max=' + mx)
        .then(() => muat());
    }

    function gambarGrafik() {
      const w = canvas.width, h = canvas.height;
      ctx.clearRect(0, 0, w, h);

      ctx.strokeStyle = '#2a2a2a'; ctx.lineWidth = 1;
      [0, 0.5, 1].forEach(p => {
        const y = h - (p * (h - 14)) - 7;
        ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke();
      });

      ctx.setLineDash([4, 4]);
      ctx.strokeStyle = 'rgba(239, 83, 80, 0.55)';
      const yKering = h - ((batasMin / 100) * (h - 14)) - 7;
      ctx.beginPath(); ctx.moveTo(0, yKering); ctx.lineTo(w, yKering); ctx.stroke();

      ctx.strokeStyle = 'rgba(66, 165, 245, 0.55)';
      const yBasah = h - ((batasMax / 100) * (h - 14)) - 7;
      ctx.beginPath(); ctx.moveTo(0, yBasah); ctx.lineTo(w, yBasah); ctx.stroke();
      ctx.setLineDash([]);

      if (riwayat.length < 2) return;
      const stepX = w / (maxTitik - 1), startX = w - ((riwayat.length - 1) * stepX);
      ctx.beginPath();
      riwayat.forEach((val, i) => {
        const x = startX + (i * stepX), y = h - ((val / 100) * (h - 14)) - 7;
        i === 0 ? ctx.moveTo(x, y) : ctx.lineTo(x, y);
      });
      ctx.strokeStyle = '#4caf50'; ctx.lineWidth = 2.5; ctx.stroke();
      ctx.lineTo(w, h - 7); ctx.lineTo(startX, h - 7); ctx.closePath();
      ctx.fillStyle = 'rgba(76, 175, 80, 0.15)'; ctx.fill();
    }

    function muat() {
      fetch('/data').then(r => r.json()).then(d => {
        batasMin = d.minBatas; batasMax = d.maxBatas;
        document.getElementById('lblTanaman').innerText = d.tanaman + ' (' + d.minBatas + '% - ' + d.maxBatas + '%)';
        document.getElementById('persen').innerText = d.persen + '%';
        document.getElementById('status').innerText = d.status;
        document.getElementById('adc').innerText = d.ema + ' / ' + d.raw;
        document.getElementById('kal').innerText = d.kering + ' - ' + d.basah;

        if (!inisialisasiSelesai) {
          inisialisasiSelesai = true;
          document.getElementById('slMin').value = d.minBatas;
          document.getElementById('slMax').value = d.maxBatas;
          document.getElementById('valMin').innerText = d.minBatas + '%';
          document.getElementById('valMax').innerText = d.maxBatas + '%';
          const sel = document.getElementById('pilihTanaman');
          let cocok = false;
          for (let i = 0; i < sel.options.length; i++) {
            if (sel.options[i].value.startsWith(d.tanaman + '|')) { sel.selectedIndex = i; cocok = true; break; }
          }
          if (!cocok) sel.value = 'Kustom|28|77';
        }

        riwayat.push(d.persen);
        if (riwayat.length > maxTitik) riwayat.shift();
        gambarGrafik();
      }).catch(() => {});
    }

    function aksi(cmd) { fetch('/kontrol?aksi=' + cmd).then(() => muat()); }
    setInterval(muat, 1000); muat();
  </script>
</body>
</html>
)rawliteral";
  server.send(200, "text/html", html);
}


void setup(void) {
  Serial.begin(115200);

  // INISIALISASI ACCESS POINT
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/kontrol", handleKontrol);
  server.begin();

  pinMode(TOUCH_PIN, INPUT_PULLDOWN);
  analogReadResolution(12);

  preferences.begin("kalibrasi", true);
  nilaiKering      = preferences.getInt("kering", 3000);
  nilaiBasah       = preferences.getInt("basah", 700);
  String savedName = preferences.getString("tanaman", "Tanaman Umum");
  int savedMin     = preferences.getInt("minLembab", 28);
  int savedMax     = preferences.getInt("maxLembab", 77);
  preferences.end();

  aturProfilTanaman(savedName, savedMin, savedMax, false);

  rawMoisture = bacaSensorStabil();
  emaMoisture = (float)rawMoisture;
  persenMoisture = constrain(map((int)emaMoisture, nilaiKering, nilaiBasah, 0, 100), 0, 100);
  ekspresiSaatIni = evalState(persenMoisture, STATE_HAPPY);
  ekspresiSebelumnya = ekspresiSaatIni;

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);
  u8g2.begin();
  u8g2.setContrast(CONTRAST_NORMAL);
}

void loop(void) {
  unsigned long sekarang = millis();

  // MODE KALIBRASI
  if (modeLayar == MODE_KALIBRASI_KERING) {
    if (sekarang - waktuFrameTerakhir >= 150) {
      waktuFrameTerakhir = sekarang;
      tampilkanLayarKalibrasi("1. KALIBRASI KERING", "Biarkan sensor kering");
    }
    return;
  }
  if (modeLayar == MODE_KALIBRASI_BASAH) {
    if (sekarang - waktuFrameTerakhir >= 150) {
      waktuFrameTerakhir = sekarang;
      tampilkanLayarKalibrasi("2. KALIBRASI BASAH", "Celupkan ke air");
    }
    return;
  }

  // BACA SENSOR
  if (sekarang - waktuBacaSensorTerakhir >= 300) {
    waktuBacaSensorTerakhir = sekarang;
    
    rawMoisture = analogRead(MOISTURE_PIN);

    // EMA
    emaMoisture = (EMA_ALPHA * rawMoisture) + ((1.0 - EMA_ALPHA) * emaMoisture);
    persenMoisture = constrain(map((int)emaMoisture, nilaiKering, nilaiBasah, 0, 100), 0, 100);

    if (modeLayar == MODE_REDUP) {

      EkspresiState stateBaru = evalState(persenMoisture, ekspresiSebelumTidur);
      
      if (stateBaru != ekspresiSebelumTidur) {
        ekspresiSaatIni = stateBaru;
        ekspresiSebelumnya = stateBaru;
        masukModeAnimasi();
      }

    } else {
      EkspresiState stateKelembaban = evalState(persenMoisture, ekspresiSebelumnya);
      ekspresiSaatIni = stateKelembaban;
      
      if (ekspresiSaatIni != ekspresiSebelumnya) {
        ekspresiSebelumnya = ekspresiSaatIni;

        if (modeLayar == MODE_ANIMASI || ekspresiSaatIni == STATE_CRY || ekspresiSaatIni == STATE_ANGRY) {
          masukModeAnimasi();
        } else if (modeLayar == MODE_STATIS) {
          statisSudahDikirim = false;
        }

      }
    }
  }

  // TIMEOUT STATE MODE_REDUP
  if (modeLayar == MODE_STATIS) {
    if (sekarang - waktuMulaiStatis >= TIMEOUT_REDUP) {
      masukModeRedup();
    }
  }

  // TIMEOUT LAYAR INFO
  if (modeLayar == MODE_INFO) {
    if (sekarang - waktuMulaiInfo >= TIMEOUT_INFO) {
      masukModeAnimasi();
    }
  }

  // RENDER ANIMASI
  const AnimatedGIF* gifAktif = getCurrentGIF();

  if (modeLayar == MODE_ANIMASI) {
    if (sekarang - waktuFrameTerakhir >= gifAktif->delays[frameSaatIni]) {
      waktuFrameTerakhir = sekarang;
      drawGIFFrame(gifAktif, frameSaatIni);
      
      frameSaatIni++;
      if (frameSaatIni >= gifAktif->frame_count) {
        frameSaatIni = 0;
        hitunganLoop++;
        
        if (hitunganLoop >= JUMLAH_LOOP_ANIMASI) {
          masukModeStatis();
        }
      }
    }
  } 
  else if (modeLayar == MODE_STATIS) {
    if (!statisSudahDikirim) {
      drawGIFFrame(gifAktif, 0);
      statisSudahDikirim = true;
    }

  } 
  else if (modeLayar == MODE_INFO) {
    if (sekarang - waktuFrameTerakhir >= 500) {
      waktuFrameTerakhir = sekarang;
      tampilkanInfoSensor();
    }
  
  }
  else if (modeLayar == MODE_REDUP) {
    if (sekarang - waktuFrameTerakhir >= gifAktif->delays[frameSaatIni]) {
      waktuFrameTerakhir = sekarang;
      drawGIFFrame(gifAktif, frameSaatIni);
      
      if (kecerahanRedup > CONTRAST_REDUP) {
        kecerahanRedup = (kecerahanRedup > 5) ? (kecerahanRedup - 5) : CONTRAST_REDUP;
        u8g2.setContrast(kecerahanRedup);
      }

      frameSaatIni++;
      if (frameSaatIni >= gifAktif->frame_count) {
        frameSaatIni = 40;
      } 
    }
  }

  server.handleClient();
  prosesTombol(sekarang);
}