# Plotter Mini Gambar Otomatis — ESP32 + Stepper A4988 + Servo SG90

Mesin gambar kecil yang menggambar sendiri di atas kertas. Dua motor
stepper NEMA17 menggeser pena pada sumbu X (kiri-kanan) dan sumbu Y
(maju-mundur), sementara servo SG90 mengangkat dan menurunkan pena.
Tekan tombol sekali, plotter menggambar kotak 50 x 50 mm beserta
diagonalnya, lalu pulang ke titik nol dan berhenti.

Video penjelasan (60 detik):
https://www.youtube.com/shorts/3dKjtpKP240

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32 DevKit | Otak alat |
| Driver A4988 (2x) | Penggerak stepper, mikrostrep 1/16 |
| Motor stepper NEMA17 (2x) | 200 langkah/putaran, 1,2 A |
| Servo SG90 | Pengangkat pena (PWM 50 Hz, 1–2 ms) |
| Sabuk GT2 + pulley 20 gigi | 40 mm per putaran (pitch 2 mm) |
| Tombol | Mulai menggambar (INPUT_PULLUP) |
| LED hijau | Menyala selama menggambar |
| Adaptor 12V 2A | Catu motor (VMOT) |
| Adaptor 5V 2A | Catu ESP32 (VIN) + servo |

## Wiring

| Dari | Ke |
|---|---|
| A4988 X STEP | ESP32 GPIO18 |
| A4988 X DIR | ESP32 GPIO19 |
| A4988 X ENABLE | ESP32 GPIO23 (aktif LOW) |
| A4988 Y STEP | ESP32 GPIO21 |
| A4988 Y DIR | ESP32 GPIO22 |
| A4988 Y ENABLE | ESP32 GPIO25 (aktif LOW) |
| A4988 MS1 / MS2 / MS3 (keduanya) | 3V3 (di-jumper, mikrostrep 1/16) |
| A4988 RESET + SLEEP (keduanya) | Digabung (jumper di driver) |
| A4988 VDD (keduanya) | ESP32 3V3 |
| A4988 VMOT (keduanya) | Adaptor 12V |
| A4988 1A / 1B / 2A / 2B | Koil motor NEMA17 (merah/biru = koil A, hijau/hitam = koil B) |
| Servo SG90 sinyal (oranye) | ESP32 GPIO26 |
| Servo SG90 VCC (merah) | 5V (bukan 3V3) |
| Servo SG90 GND (cokelat) | GND |
| Tombol | ESP32 GPIO14 → GND |
| LED hijau | ESP32 GPIO27 (seri 220 Ω ke GND) |
| Semua GND | Digabung |

Skema lengkap: [schematic.png](schematic.png)

Atur trimpot pembatas arus tiap A4988 sesuai motor: NEMA17 1,2 A →
ukur Vref = arus x 0,8 = 0,96 V di pin Vref driver. Jangan cabut kabel
motor saat driver menyala — driver bisa rusak.

## Cara kerja

1. Tekan tombol → kedua driver diaktifkan (ENABLE LOW), LED menyala.
2. Servo menurunkan pena ke kertas (sudut 60 derajat).
3. ESP32 menjalankan daftar titik pola: kotak 50 x 50 mm, lalu
   diagonal dari sudut (0,0) ke (4000,4000).
4. Tiap garis digerakkan dengan interpolasi Bresenham — kedua sumbu
   melangkah bergantian mengikuti kemiringan garis, supaya diagonal
   benar-benar lurus.
5. Kecepatan dirampingkan: lambat di awal dan akhir garis, cepat di
   tengah (jeda 2000 → 500 mikrodetik antar langkah), supaya motor
   tidak kehilangan langkah saat mulai dan berhenti.
6. Selesai menggambar, servo mengangkat pena (sudut 120 derajat),
   pena pulang ke titik nol (0,0), driver dimatikan, LED padam.
7. Tekan tombol lagi untuk menggambar ulang.

## Konfigurasi (di awal sketch)

- `LANGKAH_PER_MM` (80) — dihitung dari 200 langkah/putaran x
  mikrostrep 16, dibagi 40 mm/putaran sabuk GT2. Ganti bila pulley
  atau mikrostrep berubah.
- `SISI_KOTAK_MM` (50) — ukuran sisi kotak yang digambar.
- `BATAS_X_LANGKAH` / `BATAS_Y_LANGKAH` (8000) — area gambar 100 mm.
- `SUDUT_PENA_TURUN` (60) / `SUDUT_PENA_NAIK` (120) — sesuaikan dengan
  mekanik dudukan penamu.
- `JEDA_LAMBAT_US` (2000) / `JEDA_CEPAT_US` (500) — kecepatan ramp.
- `POLA[]` — daftar titik yang digambar. Tambah titik sendiri untuk
  gambar lain: `{x, y, penaTurun}` dalam langkah (80 langkah = 1 mm).

## Library yang dibutuhkan

| Library | Versi | Keterangan |
|---|---|---|
| ESP32Servo | 3.2.1 | Servo SG90 (WAJIB 3.2.x — 3.0.1 gagal compile di core 4.x) |

Library di atas juga tersedia sebagai ZIP di folder [`libraries/`](libraries/)
— install lewat Arduino IDE: Sketch → Include Library → Add .ZIP Library.
Pulsa STEP/DIR dikendalikan langsung dari kode, tanpa library AccelStepper.

## Compile

```sh
arduino-cli compile --fqbn esp32:esp32:esp32 PlotterMini
```

Terverifikasi 11 Des 2026: sketch 277.479 byte (21% flash),
RAM 23.340 byte (7%), ESP32 core 4.0.0.

## Lisensi

MIT — lihat [LICENSE](LICENSE).
