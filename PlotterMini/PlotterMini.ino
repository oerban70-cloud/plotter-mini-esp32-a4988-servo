// Plotter Mini Gambar Otomatis — ESP32 + 2x Stepper NEMA17 + Driver A4988 + Servo SG90
//
// Cara kerja:
//  - Dua motor stepper NEMA17 (200 langkah/putaran, 1,8 derajat per langkah)
//    menggeser pena pada dua sumbu: X (kiri-kanan) dan Y (maju-mundur).
//    Masing-masing digerakkan driver A4988 dengan mikrostrep 1/16, jadi
//    satu putaran = 200 x 16 = 3200 langkah. Sabuk GT2 (pulley 20 gigi,
//    pitch 2 mm) menempuh 40 mm per putaran, jadi 3200 / 40 = 80 langkah
//    per mm. Kotak 50 mm = 4000 langkah per sisi.
//  - Servo SG90 mengangkat dan menurunkan pena: pena turun saat menggambar,
//    pena naik saat pindah posisi supaya kertas tidak tercoret.
//  - Tekan tombol sekali: plotter menggambar pola (kotak 50 x 50 mm +
//    diagonal), lalu berhenti dan LED padam. Tekan lagi: gambar ulang.
//  - Kecepatan dirampingkan (lambat di awal dan akhir garis) supaya motor
//    tidak kehilangan langkah saat mulai dan berhenti.
//  - Pulsa STEP/DIR dikendalikan langsung dari kode (tanpa library
//    AccelStepper) dengan interpolasi Bresenham supaya garis diagonal
//    lurus: kedua sumbu melangkah bergantian mengikuti kemiringan garis.
//
// Wiring (HARUS sama dengan skema di schematic.png):
//  - Driver X: STEP -> GPIO18, DIR -> GPIO19, ENABLE -> GPIO23 (aktif LOW)
//  - Driver Y: STEP -> GPIO21, DIR -> GPIO22, ENABLE -> GPIO25 (aktif LOW)
//  - Kedua driver: MS1/MS2/MS3 di-jumper ke 3V3 (ketiganya HIGH = 1/16),
//    RESET dan SLEEP digabung (jumper di driver), VDD -> 3V3 ESP32,
//    VMOT -> adaptor 12V 2A, GND digabung.
//  - Koil X: 1A/1B/2A/2B driver X -> motor NEMA17 sumbu X (merah/biru =
//    koil A, hijau/hitam = koil B; kalau motor bergetar tapi tidak
//    berputar, tukar satu pasang koil). Sama untuk sumbu Y.
//  - Servo SG90: sinyal (oranye) -> GPIO26, merah -> 5V, cokelat -> GND.
//    Servo TIDAK boleh disuplai dari pin 3V3 ESP32 (arusnya tidak cukup).
//  - Tombol start -> GPIO14 -> GND (INPUT_PULLUP, aktif LOW)
//  - LED status -> GPIO27 (seri resistor 220 ohm ke GND, aktif HIGH)
//
//  PENTING: atur trimpot pembatas arus tiap A4988 sesuai motor (NEMA17
//  1,2 A: ukur Vref = arus x 0,8 = 0,96 V di pin Vref driver).
//  JANGAN cabut kabel motor saat driver menyala — driver bisa rusak.
//
// Library yang dibutuhkan: ESP32Servo 3.2.1 (sudah terinstal).
// Compile: arduino-cli compile --fqbn esp32:esp32:esp32 PlotterMini
// (terverifikasi 11 Des 2026: lihat upload-metadata.md)

#include <ESP32Servo.h>

// ---------- KONFIGURASI PIN ----------
const int PIN_STEP_X = 18;    // A4988 X: STEP
const int PIN_DIR_X = 19;     // A4988 X: DIR (HIGH = X bertambah)
const int PIN_ENABLE_X = 23;  // A4988 X: ENABLE, aktif LOW
const int PIN_STEP_Y = 21;    // A4988 Y: STEP
const int PIN_DIR_Y = 22;     // A4988 Y: DIR (HIGH = Y bertambah)
const int PIN_ENABLE_Y = 25;  // A4988 Y: ENABLE, aktif LOW
const int PIN_SERVO = 26;     // Servo SG90 pengangkat pena
const int PIN_TOMBOL = 14;    // tombol start, aktif LOW
const int PIN_LED = 27;       // LED status, aktif HIGH

// ---------- KONFIGURASI MEKANIK ----------
const int LANGKAH_PER_PUTARAN = 200;  // NEMA17: 1,8 derajat per langkah
const int MIKROSTEP = 16;             // MS1=MS2=MS3=HIGH -> 1/16
const int MM_PER_PUTARAN = 40;        // pulley GT2 20 gigi x pitch 2 mm
// Langkah per mm = 200 x 16 / 40 = 80 langkah/mm
const long LANGKAH_PER_MM =
    (long)LANGKAH_PER_PUTARAN * MIKROSTEP / MM_PER_PUTARAN;
const long SISI_KOTAK_MM = 50;        // kotak 50 x 50 mm
const long SISI_KOTAK_LANGKAH = SISI_KOTAK_MM * LANGKAH_PER_MM;  // 4000
const long BATAS_X_LANGKAH = 8000;    // area gambar 100 mm (sumbu X)
const long BATAS_Y_LANGKAH = 8000;    // area gambar 100 mm (sumbu Y)

// ---------- KONFIGURASI SERVO ----------
const int SUDUT_PENA_TURUN = 60;   // pena menyentuh kertas (sesuaikan mekanik)
const int SUDUT_PENA_NAIK = 120;   // pena terangkat dari kertas
const int TUNGGU_SERVO_MS = 300;   // waktu servo mencapai sudutnya

// ---------- KONFIGURASI KECEPATAN ----------
// Jeda antar langkah: makin kecil makin cepat. Dirampingkan di gerakKe():
// lambat di awal dan akhir garis, cepat di tengah.
const int JEDA_LAMBAT_US = 2000;  // ~250 langkah/detik saat mulai/berhenti
const int JEDA_CEPAT_US = 500;    // ~1000 langkah/detik di tengah garis
const int LEBAR_PULSA_US = 2;     // pulsa STEP minimal 1 us (datasheet A4988)
const int BAGIAN_RAMP_PERSEN = 25;  // 25% langkah awal/akhir untuk ramp

// ---------- POLA GAMBAR ----------
// Daftar titik yang dilewati pena, berurutan. penaTurun = true berarti
// pena menempel kertas selama bergerak ke titik itu (menggambar garis);
// false berarti pena terangkat (pindah posisi tanpa menggambar).
struct Titik {
  long x;         // posisi sumbu X (langkah dari titik nol)
  long y;         // posisi sumbu Y (langkah dari titik nol)
  bool penaTurun; // true = menggambar, false = pindah
};
const Titik POLA[] = {
    {0, 0, false},                        // pulang ke titik nol, pena naik
    {0, 0, true},                         // pena turun, mulai menggambar
    {SISI_KOTAK_LANGKAH, 0, true},        // sisi bawah kotak
    {SISI_KOTAK_LANGKAH, SISI_KOTAK_LANGKAH, true},  // sisi kanan kotak
    {0, SISI_KOTAK_LANGKAH, true},        // sisi atas kotak
    {0, 0, true},                         // sisi kiri kotak, kotak selesai
    {SISI_KOTAK_LANGKAH, SISI_KOTAK_LANGKAH, true},  // diagonal kotak
};
const int JUMLAH_TITIK = sizeof(POLA) / sizeof(POLA[0]);

// ---------- STATE ----------
Servo pena;
long posisiX = 0;  // posisi pena sekarang, sumbu X (langkah)
long posisiY = 0;  // posisi pena sekarang, sumbu Y (langkah)
bool sedangMenggambar = false;

// Satu pulsa STEP ke driver sumbu yang diminta.
void pulsaLangkah(int pinStep) {
  digitalWrite(pinStep, HIGH);
  delayMicroseconds(LEBAR_PULSA_US);
  digitalWrite(pinStep, LOW);
}

// Gerakkan pena ke (targetX, targetY) dengan garis lurus (Bresenham:
// sumbu yang jaraknya lebih jauh melangkah tiap iterasi, sumbu satunya
// melangkah berkala mengikuti kemiringan) dan kecepatan dirampingkan.
void gerakKe(long targetX, long targetY) {
  // Jepit target di dalam area gambar supaya pena tidak menabrak bingkai.
  targetX = constrain(targetX, 0, BATAS_X_LANGKAH);
  targetY = constrain(targetY, 0, BATAS_Y_LANGKAH);
  long dx = targetX - posisiX;
  long dy = targetY - posisiY;
  long jarakX = abs(dx);
  long jarakY = abs(dy);
  long langkahTotal = max(jarakX, jarakY);
  if (langkahTotal == 0) {
    return;
  }
  digitalWrite(PIN_DIR_X, dx >= 0 ? HIGH : LOW);
  digitalWrite(PIN_DIR_Y, dy >= 0 ? HIGH : LOW);
  delayMicroseconds(LEBAR_PULSA_US);

  long sisaX = 0;  // penampung error Bresenham sumbu X
  long sisaY = 0;  // penampung error Bresenham sumbu Y
  long langkahRamp = langkahTotal * BAGIAN_RAMP_PERSEN / 100;
  if (langkahRamp < 1) {
    langkahRamp = 1;
  }
  for (long i = 0; i < langkahTotal; i++) {
    // Jeda dirampingkan: lambat di awal, cepat di tengah, lambat di akhir.
    long jarakDariUjung = min(i, langkahTotal - 1 - i);
    int jedaUs;
    if (jarakDariUjung >= langkahRamp) {
      jedaUs = JEDA_CEPAT_US;
    } else {
      // Interpolasi linear lambat -> cepat selama fase ramp.
      jedaUs = JEDA_LAMBAT_US -
               (JEDA_LAMBAT_US - JEDA_CEPAT_US) * jarakDariUjung / langkahRamp;
    }
    sisaX += jarakX;
    if (sisaX >= langkahTotal) {
      sisaX -= langkahTotal;
      pulsaLangkah(PIN_STEP_X);
      posisiX += (dx >= 0) ? 1 : -1;
    }
    sisaY += jarakY;
    if (sisaY >= langkahTotal) {
      sisaY -= langkahTotal;
      pulsaLangkah(PIN_STEP_Y);
      posisiY += (dy >= 0) ? 1 : -1;
    }
    delayMicroseconds(jedaUs);
  }
}

// Turunkan pena ke kertas.
void penaTurun() {
  pena.write(SUDUT_PENA_TURUN);
  delay(TUNGGU_SERVO_MS);
}

// Angkat pena dari kertas.
void penaNaik() {
  pena.write(SUDUT_PENA_NAIK);
  delay(TUNGGU_SERVO_MS);
}

// Gambar seluruh pola dari daftar POLA, lalu pulang ke titik nol.
void gambarPola() {
  digitalWrite(PIN_ENABLE_X, LOW);  // aktifkan driver X
  digitalWrite(PIN_ENABLE_Y, LOW);  // aktifkan driver Y
  digitalWrite(PIN_LED, HIGH);      // LED menyala selama menggambar
  for (int i = 0; i < JUMLAH_TITIK; i++) {
    if (POLA[i].penaTurun) {
      penaTurun();
    } else {
      penaNaik();
    }
    gerakKe(POLA[i].x, POLA[i].y);
  }
  penaNaik();
  gerakKe(0, 0);                    // pulang ke titik nol
  digitalWrite(PIN_LED, LOW);
  digitalWrite(PIN_ENABLE_X, HIGH);  // matikan driver, motor dingin saat idle
  digitalWrite(PIN_ENABLE_Y, HIGH);
}

// Tunggu tombol ditekan (debounce sederhana, aktif LOW).
bool tombolDitekan() {
  if (digitalRead(PIN_TOMBOL) == LOW) {
    delay(50);
    return digitalRead(PIN_TOMBOL) == LOW;
  }
  return false;
}

void setup() {
  pinMode(PIN_STEP_X, OUTPUT);
  pinMode(PIN_DIR_X, OUTPUT);
  pinMode(PIN_ENABLE_X, OUTPUT);
  pinMode(PIN_STEP_Y, OUTPUT);
  pinMode(PIN_DIR_Y, OUTPUT);
  pinMode(PIN_ENABLE_Y, OUTPUT);
  pinMode(PIN_TOMBOL, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_ENABLE_X, HIGH);  // driver mati saat idle
  digitalWrite(PIN_ENABLE_Y, HIGH);
  digitalWrite(PIN_LED, LOW);
  pena.attach(PIN_SERVO);
  penaNaik();  // pena terangkat saat dinyalakan
}

void loop() {
  if (!sedangMenggambar && tombolDitekan()) {
    sedangMenggambar = true;
    gambarPola();
    sedangMenggambar = false;
    // Tunggu tombol dilepas supaya satu tekanan = satu gambar.
    while (digitalRead(PIN_TOMBOL) == LOW) {
      delay(50);
    }
  }
}
