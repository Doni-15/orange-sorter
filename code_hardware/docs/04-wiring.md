# 04 — Panduan wiring fisik Orange Sorter MVP v1

> [!CAUTION]
> Putusan QA saat ini NO-GO untuk commissioning fisik. Firmware 018 dan instruksi kelistrikan/fault-injection yang berkonflik dalam arsip 018 tidak layak digunakan untuk commissioning. Produksi tetap DISARMED. [Status remediasi](../../artifact/020-independent-qa-remediation/000-checkpoint.md)

Gunakan [diagram Wokwi MVP](../diagram.json) dan [SVG perakitan fisik](figures/wiring-physical.svg) bersama panduan ini. Cocokkan tag kabel di SVG dengan tabel pin-by-pin. Ilustrasi menunjukkan bentuk komponen dan posisi soket tanpa skala. Nama barang, jumlah pengadaan, dan rating minimum mengikuti [PROJECT_BASELINE.md §§2–3](../../PROJECT_BASELINE.md#2-hardware-baseline--locked). Label A–E mengikuti area di diagram. Persetujuan dan prosedur bench terpisah diperlukan sebelum memberi daya pada rakitan.

![Perakitan fisik Orange Sorter dengan sumber daya, terminal P/G, sensor, breadboard, dan dua servo](figures/wiring-physical.svg)

> [!CAUTION]
> Cabut USB laptop dan charger sebelum memasang atau memindahkan kabel. Rail A dan B hanya bergabung di GND. Biarkan pin VIN ESP32 kosong. Pisahkan jalur daya servo dari breadboard. Hubungkan GPIO18 hanya ke titik tengah pembagi yang sudah diperiksa. Lepas horn kedua servo pada pemeriksaan awal.

## 1. Orientasi dan label

- **A — Sumber.** Rail A adalah kabel USB data dari laptop ke port USB ESP32. Keluaran ESP32 yang dipakai pada header hanya `3V3` untuk sensor warna. Rail B adalah jalur charger Infinix 45 W dalam mode nominal 5 V / 3 A melalui USB-C female screw terminal dengan CC bawaan. Gunakan terminal bertanda `VBUS/+` dan `GND/−`. Biarkan sambungan USB-C lain kosong jika tersedia.
- **B — Distribusi.** Tempel label **P** pada terminal common bus positif Rail B dan **G** pada terminal common bus star GND. Nomori soket masing-masing **1–8** dari ujung yang diberi tanda. P dan G adalah dua bus terpisah. Semua soket pada satu blok harus tersambung internal. Redam tarikan kabel sehingga konduktor tetap terjepit.
- **C — ESP32 dan breadboard.** Diagram memakai breadboard 400 titik dengan `a–e` di atas celah tengah dan `f–j` di bawah. Contoh `10b` berarti kolom 10 baris b. Dalam satu kolom, lubang a–e terhubung satu sama lain. Lubang f–j adalah jalur terpisah. Rail panjang atas `+` adalah 3,3 V dan rail panjang atas `−` adalah GND. Pada 830 titik, pakai posisi di segmen yang sama sesuai tabel dan cek kontinuitas rail sampai posisi 22. Kedua rail panjang bawah dibiarkan kosong.
- **D — Sensor.** Pakai label header yang tercetak pada breakout. Pada TCS34725, sambungkan pin suplai yang dinyatakan menerima 3,3 V oleh breakout aktual. Diagram menyebutnya `VCC`. Biarkan `INT` kosong. Bila breakout punya pin kontrol LED terpisah, ikuti penandaan breakout untuk konfigurasi LED bawaan dan biarkan tanpa jumper jika sudah aktif secara bawaan. Empat pin HC-SR04 yang dipakai adalah `VCC`, `TRIG`, `ECHO`, dan `GND`.
- **E — Servo.** Gunakan satu konektor tiga pin berkabel per servo. Cocokkan setiap posisi housing dengan pinout aktual sebelum dicolok. Pada kabel servo yang lazim, ground cokelat atau hitam, `V+` merah, dan `SIG` oranye. Kabel merah dan hitam AWG 18–20 adalah jalur distribusi daya. Jumper oranye hanya membawa sinyal. Gunakan pigtail yang ujung dayanya dapat dijepit di terminal dan ujung sinyalnya dapat dipasangkan ke jumper atau header ESP32 sesuai jenisnya. Jangan memasukkan serabut longgar ke konektor sinyal.

## 2. Wiring pin-by-pin

**Jenis sambungan.** `FF` menghubungkan dua header jantan. `MF` menghubungkan lubang breadboard (ujung jantan) ke header jantan (ujung betina). `MM` menghubungkan dua lubang breadboard. Untuk terminal skrup, jepit ujung konduktor yang memang sesuai tipe terminal. Untuk jalur sensor dari P/G ke breadboard, gunakan ujung terminal yang kompatibel dan ujung pin jantan untuk breadboard. Pada rakitan tanpa solder, pakai kabel atau pigtail yang sudah sesuai kedua ujung. Hentikan pemasangan bila kabel aktual tidak bisa dijepit atau dikunci dengan benar.

| Dari | Ke | Kabel/konektor | Fungsi |
|---|---|---|---|
| Port USB laptop | Port USB ESP32 | Kabel USB data ESP32 | Rail A. Sambungkan hanya ketika diizinkan pada tahap bench. |
| Charger Infinix 45 W | Port USB-C female screw terminal | Kabel charger yang ada | Rail B nominal 5 V / 3 A, tanpa pemicu fast charging. |
| USB-C screw terminal `VBUS/+` | **P1** | Merah AWG 18–20, jepit kedua ujung | Jalur positif utama Rail B. |
| USB-C screw terminal `GND/−` | **G1** | Hitam AWG 18–20, jepit kedua ujung | Return utama Rail B. |
| ESP32 `GND.1` | **G5** | Hitam, ujung betina ke header ESP dan ujung kompatibel ke terminal | Satu sambungan fisik Rail A ke star GND. Pada diagram, pilih pin GND di sisi header 3V3. |
| ESP32 `3V3` | Rail atas `+` posisi 1 (`tp.1`) | Merah MF | 3,3 V Rail A. |
| **G8** | Rail atas `−` posisi 2 (`tn.2`) | Hitam, jepit di G8 dan colok ujung jantan ke breadboard | Ground breadboard. |
| Rail atas `+` posisi 20 (`tp.20`) | TCS34725 `VCC/VIN` yang kompatibel 3,3 V | Merah MF | Suplai sensor warna. |
| Rail atas `−` posisi 22 (`tn.22`) | TCS34725 `GND` | Hitam MF | Return sensor warna. |
| ESP32 `D21` | TCS34725 `SDA` | Biru FF | I²C SDA. |
| ESP32 `D22` | TCS34725 `SCL` | Kuning FF | I²C SCL, 100 kHz. |
| **P4** | BB `21j` | Merah, ujung terminal dan pin jantan | Rail B untuk HC-SR04; strip 21 f–j. |
| **G4** | BB `23j` | Hitam, ujung terminal dan pin jantan | GND lokal HC-SR04; strip 23 f–j. |
| BB `21i` | HC-SR04 `VCC` | Merah MF | 5 V dari P4. |
| BB `23i` | HC-SR04 `GND` | Hitam MF | Return ke G4. |
| ESP32 `D5` | HC-SR04 `TRIG` | Hijau FF | Trigger, GPIO5. |
| HC-SR04 `ECHO` | BB `4a` | Ungu MF | ECHO mentah. |
| BB `4b` | BB `10b` | Satu resistor **1,2 kΩ** (R1) | Resistor seri sisi ECHO. |
| BB `10d` | BB `16d` | Satu resistor **2 kΩ** (R2) | Resistor sisi ground. |
| BB `16e` | Rail atas `−` posisi 6 (`tn.6`) | Hitam MM | Return pembagi ke star GND via G8. |
| BB `10a` | ESP32 `D18` | Ungu MF, sambungkan ke ESP setelah cek pembagi | Titik tengah R1/R2. |
| **P2** dan **G2** | Konektor SG90 S1 `V+` dan `GND` | Merah/hitam AWG 18–20 dan pigtail berkunci sesuai pinout | Suplai servo langsung dari terminal. |
| ESP32 `D23` | Konektor SG90 S1 `SIG` | Oranye, ujung betina di ESP dan pasangan pigtail di sisi servo | PWM S1 nominal 50 Hz. |
| **P3** dan **G3** | Konektor MG996R S2 `V+` dan `GND` | Merah/hitam AWG 18–20 dan pigtail berkunci sesuai pinout | Suplai servo langsung dari terminal. |
| ESP32 `D19` | Konektor MG996R S2 `SIG` | Oranye, ujung betina di ESP dan pasangan pigtail di sisi servo | PWM S2 nominal 50 Hz. |
| **P5** dan **G6** | **C1** 1000 µF / 16 V | Jepit kaki positif ke P5 dan kaki bertanda strip negatif ke G6 | Elektrolit paralel pada Rail B. |
| **P6** dan **G7** | **C2** 100 nF | Satu kaki di P6 dan satu di G7 | Keramik dekopling terminal, tanpa polaritas. |
| BB `21f` dan `23f` | **C3** 100 nF | Masukkan kaki ke dua strip terpisah di dekat jalur suplai HC | Keramik dekopling lokal, tanpa polaritas. |

Kapasitor dipasang paralel pada Rail B. Sebelum menjepit kaki C1/C2, periksa bahwa terminal aktual menerima kaki solid dengan ukuran tersebut. Atur posisi kedua blok agar kaki terjepit tanpa tarikan pada badan kapasitor dan konduktor P/G tidak dapat bersentuhan. Jika kaki tidak menjangkau, gunakan hanya kabel berisolasi yang sudah disetujui dengan sambungan mekanis yang benar-benar kompatibel. Hentikan pemasangan bila fit atau isolasinya meragukan.

**P7–P8** kosong. **G1–G8** memiliki fungsi seperti pada tabel. Jalur suplai servo berhenti di P2/G2 dan P3/G3 sehingga tidak melalui breadboard. Simpan satu resistor cadangan 1,2 kΩ dan satu resistor cadangan 2 kΩ di luar rangkaian.

## 3. Urutan pemasangan tanpa solder

1. **Siapkan rakitan tanpa daya.** Cabut kedua sumber. Lepas kedua horn termasuk horn aluminium 25T MG996R. Tentukan orientasi breadboard, tandai blok P dan G, lalu cek bahwa masing-masing blok benar-benar common bus.
2. **Rakit distribusi.** Pasang pembawa kabel USB-C ke P1/G1. Sambungkan C1 ke P5/G6 dan C2 ke P6/G7 dengan polaritas C1 sesuai tabel. Uji kekencangan dan pastikan tembaga terbuka tidak menyentuh blok lawan.
3. **Pasang jalur sensor.** Hubungkan G5 ke ESP32 GND dan G8 ke rail atas `−`. Hubungkan 3V3 ke rail atas `+`. Colok suplai serta SDA/SCL TCS34725. Dari P4/G4, buat dua strip pendek lokal HC-SR04 pada `21j` dan `23j`, lalu pasang C3 di `21f`/`23f`. Sambungkan HC VCC, GND dan TRIG sesuai tabel.
4. **Rakit pembagi.** Masukkan R1 di `4b`/ `10b`, R2 di `10d`/ `16d`, jumper `16e` ke rail atas `−`, lalu jumper HC ECHO ke `4a`. Siapkan jumper `10a` ke D18 dan biarkan ujung D18 terlepas sampai pemeriksaan pembagi selesai.
5. **Pasang loom servo.** Jepit jalur daya dan return dari kedua konektor sesuai P2/G2 dan P3/G3. Pasang sinyal dari D23/D19 ke pigtail yang tepat. Periksa pinout sebelum menghubungkan servo. Pertahankan servo dan sumber daya terlepas sampai prosedur bench disetujui.
6. **Periksa pekerjaan bersama anggota tim kedua.** Telusuri setiap sambungan dari label asal ke tujuan. Jangan menyambungkan kedua sumber sebelum checklist pra-daya selesai dan izin bench diberikan.

## 4. Checklist pra-daya dan validasi terpisah

- [ ] Dengan kedua sumber tercabut, periksa label P/G dan polaritas C1. Periksa VBUS USB-C ke P1, GND USB-C ke G1, dan pinout servo. Pastikan ujung kabel terjepit rapat, tanpa serabut lepas.
- [ ] Periksa common ground dari ESP32 GND ke G, HC GND, TCS GND dan kedua konektor servo. Periksa tidak ada sambungan konduktif yang mengikat Rail A positif ke Rail B positif atau P langsung ke G. Kapasitor dapat menyebabkan bunyi kontinuitas sesaat saat mengisi dari meter. Jika bacaan meragukan, urai pengukuran per cabang dalam kondisi tanpa daya.
- [ ] Periksa R1 1,2 kΩ dan R2 2 kΩ sebelum dipasang atau dengan satu kaki dilepas. Telusuri ECHO ke R1, node `10a` ke kedua resistor, dan R2 ke GND. Pertahankan D18 terlepas sampai level ECHO terukur. Pada masukan 5,0 V, titik tengah nominal `5,0 × 2,0 / (1,2 + 2,0) = 3,125 V`.
- [ ] Periksa tidak ada kabel menuju ESP32 VIN dan tidak ada jalur servo yang melewati breadboard. Periksa rated current charger, kabel, konektor dan terminal dari bukti perangkat aktual. Tangani perlindungan arus lebih dan hubung singkat sesuai baseline. Operasi tanpa sekring eksternal tetap bersyarat pada hasil pemeriksaan tersebut.
- [ ] Pada bench yang disetujui, dengan horn lepas, ukur Rail B dan polaritas sebelum menyambung beban. Validasi kestabilan ketika berbeban dengan prosedur tim. Saat HC-SR04 diberi trigger pada bench, gunakan osiloskop dengan ground probe di common GND untuk memeriksa amplitudo dan transien ECHO pada `10a`. Pertahankan D18 terlepas selama pengukuran. Multimeter dapat dipakai untuk cek tegangan DC, resistor dan kontinuitas. Cabut kedua sumber sebelum menyelesaikan sambungan. Cek cold boot ESP32 dengan TRIG di GPIO5. Perubahan ke fallback GPIO25 memerlukan bukti dan persetujuan Doni.

Komponen fisik rakitan belum diuji melalui panduan ini. [Protokol bench dan bukti akademik](09-testing.md)

## 5. Catatan sensor dan fixture

GPIO5 adalah pin strapping ESP32. Pertahankan pemetaan pada `Pins.hpp` dan rekam cold boot sebelum penerimaan fisik. LED bawaan TCS34725 digunakan dalam ruang pengukuran dan konfigurasi breakout aktual perlu diperiksa. Wokwi merepresentasikan sambungan daya, nilai R1/R2 dan jalur ECHO secara virtual, tanpa mengukur level, transien atau proteksi daya. OLED pada fixture akademik tetap terpisah dari diagram MVP. [Pemetaan 19/19, fixture, dan limitasi](05-wokwi.md)
