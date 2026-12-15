# Stage 4 — Implementasi aktuator S1 dan S2

12 Desember 2026, 08:04–08:18 WIB. Codex. **`PARTIAL`** dengan implementasi dan verifikasi lokal selesai. Doni memberi `APPROVE STAGE 4` dan `APPROVE WOKWI ASSEMBLY ROADMAP ADJUSTMENT`. Stage 1–3 tetap `PARTIAL`. [Rencana yang disetujui](001-plan.md) · [Indeks progres](../README.md)

Baseline `master` di `89e05c1a25a2f7be879b9d2321c39224c37d5be2` dengan pekerjaan sebelumnya di working tree. Perbandingan SHA-256 terhadap file awal di luar scope melindungi driver Stage 1–3, konfigurasi aktif, dependensi, wiring aktual, diagram Wokwi dan OpenGL. Diff dokumentasi baseline terbatas pada penyesuaian jadwal assembly. BOM 19 jenis, GPIO dan desain REV D-S v1.2 EC-01 dipertahankan.

## File dan keputusan

| File | Perubahan |
|---|---|
| [GateActuator.cpp](../../code_hardware/src/hardware/GateActuator.cpp) · [GateActuator.hpp](../../code_hardware/include/hardware/GateActuator.hpp) | S1 close/open, pembalikan untuk close saat membuka, state software, attach, detach dan recovery. |
| [SortingActuator.cpp](../../code_hardware/src/hardware/SortingActuator.cpp) · [SortingActuator.hpp](../../code_hardware/include/hardware/SortingActuator.hpp) | S2 W1/W2/W3 dan standby. `None` dan enum invalid ditolak. Target berbeda saat bergerak mendapat `Busy`. |
| [ServoMotion.hpp](../../code_hardware/src/hardware/detail/ServoMotion.hpp) | Mapping, validasi PWM, slew, pemeriksaan route LEDC dan kepemilikan kanal. |
| [Smoke 06](../../code_hardware/test/hardware/smoke_06_servo_s1.cpp) · [Smoke 07](../../code_hardware/test/hardware/smoke_07_servo_s2.cpp) · [ServoSmoke.hpp](../../code_hardware/test/hardware/ServoSmoke.hpp) | Mode driver produksi dan mode sudut manual yang eksklusif per GPIO. Setup GPIO `INPUT` dan arm eksplisit. |
| [Native actuator suite](../../code_hardware/test/native/test_actuators/test_main.cpp) · [ESP32Servo shim](../../code_hardware/test/native/support/ESP32Servo.h) · [Peripheral Manager shim](../../code_hardware/test/native/support/esp32-hal-periman.h) | Tes perilaku 20 driver/helper dan tiga alur harness. Model membedakan klaim library, registry pin, duty per kanal dan kegagalan pelepasan. |
| [platformio.ini](../../code_hardware/platformio.ini) | Filter untuk menautkan driver produksi ke smoke 06/07 dan native. Pinned ESP32Servo 6.0.0 dan konfigurasi build tetap. |
| [Kontrak firmware](../../code_hardware/docs/06-firmware-contracts.md) · [Prosedur pengujian](../../code_hardware/docs/09-testing.md) · [Matriks keterlacakan](../../code_hardware/docs/11-requirements-traceability.md) | Perilaku, komando smoke dan verifikasi aktual Stage 4. Matriks juga mencatat penerimaan lokal Stage 3 dan gate assembly. |
| [PROJECT_BASELINE.md](../../PROJECT_BASELINE.md#9-wokwi-assembly-reference--locked) · [Roadmap](../../code_hardware/docs/10-development-roadmap.md#wokwi-assembly-reference--after-stage-4) · [Dokumentasi Wokwi](../../code_hardware/docs/05-wokwi.md) · [Indeks](../README.md) | Jadwal assembly yang disetujui, tanpa realisasi diagram pada siklus ini. |
| [Bukti verifikasi](evidence/001-verification.md) · [Skrip replay mutasi](evidence/replay_mutations.py) | Command dan bukti baseline, RED/GREEN, lima mutasi dan regresi akhir. |

API publik dan nilai enum tetap. Model kepemilikan menggunakan satu instance berumur panjang per PWM dan satu task pemanggil. `begin()` memeriksa channel nonnegatif, flag `attached()` dan registrasi pin/channel di Peripheral Manager Arduino-ESP32 3.3.12 sebelum penulisan pertama. Channel 0 diterima bila route cocok. Kegagalan membersihkan klaim dan route baru dari percobaan tersebut. Kanal sehat pada pin lain tetap beroperasi. Bila route milik aktuator lain tersisa setelah detach gagal, attach baru ditunda sampai route tersebut dibersihkan.

Repeated command dan `begin()` pada actuator sehat mempertahankan jadwal. Satu tick menulis maksimal satu langkah, termasuk setelah rollover atau keterlambatan scheduler. Langkah terakhir dipotong tepat ke target. `currentAngleDeg()` melaporkan setpoint terakhir yang diminta. Nilai awal sebelum command pertama adalah default software. `isMoving() == false` berarti software tidak sedang melakukan slew. Jeda fisik dan interlock dilakukan oleh pemanggil tahap integrasi.

Mode smoke normal memakai `ARM 0` lalu `OPEN`/`CLOSE` atau `W1`/`W2`/`W3`. Pemilihan mode berikutnya memerlukan `DETACH` atau `STOP`. Mode `CAL ARM 0` mempertahankan pilihan sudut melalui `ANG <deg>` dan `MECH <deg>`, dengan mapping dan langkah yang sama. Input malformed, NaN, infinity dan sudut di luar batas ditolak. Penggunaan perangkat fisik tetap menunggu izin terpisah dan validasi daya. Uji awal hanya tanpa horn.

## Pemilik konstanta dan mapping

| Pemilik | Nilai aktif atau turunan |
|---|---|
| [Pins.hpp](../../code_hardware/include/config/Pins.hpp) | S1 GPIO 23, S2 GPIO 19. |
| [HardwareConfig.hpp](../../code_hardware/include/config/HardwareConfig.hpp) | 50 Hz. S1 0°–90°, 500–1500 µs. S2 −38°–+38°, netral servo 90°, skala penuh 500–2500 µs, W1/W2/W3 −35°/0°/+35°. Kedua flag inversi `false`. |
| [SystemConfig.hpp](../../code_hardware/include/config/SystemConfig.hpp) | Slew 2° dan interval 15 ms. Console 115.200 baud. Jeda 1–2 detik dari PAS dan nominal 1,2 detik tetap tanggung jawab integrasi. |
| [ClassificationResult.hpp](../../code_hardware/include/models/ClassificationResult.hpp) | Identitas `TargetBin::None`, W1, W2, W3. |
| [ServoMotion.hpp](../../code_hardware/src/hardware/detail/ServoMotion.hpp) | Skala mapping servo 0°–180°, rumus interpolasi dan pembulatan. S1 CLOSED/OPEN diminta 500/1500 µs. S2 W1/W2/W3 diminta 1111/1500/1889 µs, dengan envelope efektif turunan 1078–1922 µs. Mount inversion mengubah tanda pemetaan, dengan makna target mekanik yang sama. |

Endpoint, orientasi dan timing fisik tetap **`CALIBRATION_REQUIRED`**. Technical debt S2 dicatat tanpa edit OpenGL. JSON geometri memuat 1110/1500/1890 µs. Tampilan kinematika memakai pasangan ujung itu untuk rentang −38°..+38°, sehingga pada −35°/0°/+35° tampil 1141/1500/1859 µs. Sinkronisasi harus mengikuti bukti kalibrasi fisik dan keputusan pemilik. [Geometri](../../simulasi_opengl/config/geometry.json) · [Kinematics](../../simulasi_opengl/src/mechanical/Kinematics.cpp) · [Audit sebelumnya](../001-stage-01-color-sensor/002-reconciliation-and-plan.md)

## Acceptance dan hasil aktual

| Pemeriksaan | Command atau bukti | Hasil |
|---|---|---|
| Baseline sebelum perubahan source | `pio test -e native` dan `pio run -e smoke_06_servo_s1 -e smoke_07_servo_s2` | Exit 0 masing-masing. 36/36 native, 2/2 build. |
| TDD inti | `pio test -e native -f native/test_actuators`; eksekusi langsung `.pio/build/native/program` | Stub menghasilkan 16 kegagalan assertion dari 19, Unity exit 16. GREEN 19/19, exit 0. |
| Review pemulihan detach | Kasus route S1 masih hidup setelah library melepas klaim. Tes menjalankan `S2.begin()` pada kondisi itu. | RED 1 assertion, lalu GREEN 20/20 setelah guard. Shim mengikat duty ke channel sehingga dua GPIO pada channel yang sama akan berbagi update. |
| Native akhir | `pio test -e native` | Exit 0, **59/59**. Semua 36 baseline lulus, ditambah 23 tes. |
| Mutasi sementara | [Skrip dan output](evidence/001-verification.md#mutasi) | Kontrol 23/23. Pemeriksaan registry hilang, arah S2 terbalik, catch-up, guard route tersisa hilang, dan prefix ARM yang terlalu permisif masing-masing ditangkap. Hash source asli identik. |
| Build ESP32 | `pio run -e esp32doit-devkit-v1 -e smoke_06_servo_s1 -e smoke_07_servo_s2` | Exit 0, **3/3**. Simbol driver `begin()` dan `tick()` pada ELF smoke masing-masing terkonfirmasi. Kompilasi smoke awal menemukan konflik nama enum/parameter template, lalu berhasil setelah koreksi. |
| Wokwi runtime | Pemeriksaan lingkungan tanpa membaca isi token | **`NOT RUN`**. Token tidak tersedia dan fixture servo 06/07 terpisah belum tersedia. |
| Bench, daya dan kalibrasi | Tidak dijalankan | **`PENDING_PHYSICAL_VALIDATION`**. Cold boot, pulsa awal, arus, tegangan, endpoint dan jeda stabil masih terbuka. |

Review independen dilakukan read-only. Temuan guard kanal mendapat tes RED sebelum diperbaiki. Mitigasinya memeriksa klaim ESP32Servo untuk route aktuator lain sebelum attach dan menolak penggunaan kanal bersama sebelum menulis PWM. Review juga menemukan bahwa ESP32Servo bisa mencetak error dari attach kedua ketika registrasi pertama sudah berhasil. Prosedur smoke mencatat cara membaca log harness. Proses memakai skill lokal `using-superpowers`, `executing-plans`, `test-driven-development`, `systematic-debugging`, `requesting-code-review` dan `verification-before-completion` secara manual. Checklist dan bukti persisten ada di artifact.

## Limitasi dan handoff

- ESP32Servo menyimpan dan meneruskan permintaan pulsa melalui API `void`. Core dapat memuat duty lama saat attach dan library default menghitung pulsa pada timer 10-bit dengan truncation. Sebagai contoh, permintaan 500 µs menjadi 25 tick (sekitar 488 µs ideal pada 50 Hz). Angka itu hasil hitung, belum pengukuran. First pulse, batas waveform dan respons mekanik perlu diukur sebelum horn dipasang. Saat detach, gate dan guide dapat bergeser jika beban atau mekanisme menggerakkannya.
- Alokasi channel ESP32Servo dapat berhenti di `while (1)` bila pool penuh. Scope verifikasi mencakup dua aktuator dengan kepemilikan GPIO eksklusif. Penambahan pengguna LEDC memerlukan audit alokasi pada tahap integrasi. Periode PWM sekitar 20 ms dan update nominal 15 ms dapat jatuh pada frame yang sama.
- Stage 4 berhenti setelah verifikasi lokal. Pekerjaan berikutnya **Wokwi Assembly Reference** yang mencakup 19/19 jenis barang, wiring pemula, power dan polaritas, pembagi ECHO, konektor servo, serta pemetaan komponen simulated/visual. Selesaikan setelah Stage 4 dan sebelum perakitan pertama atau Stage 5, mana yang lebih dahulu. Full-system integration testing tetap Stage 17. Baca baseline §9, roadmap dan indeks sebelum memulai. [Jadwal yang disetujui](../../code_hardware/docs/10-development-roadmap.md#wokwi-assembly-reference--after-stage-4)

## Source lengkap untuk code review

### GateActuator.cpp

[File repository](../../code_hardware/src/hardware/GateActuator.cpp)

```cpp
#include "hardware/GateActuator.hpp"

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "detail/ServoMotion.hpp"

namespace orange_sorter::hardware {
namespace {
using config::HardwareConfig;
using config::Pins;

constexpr auto kPin = Pins::kServoGateS1Pwm;
constexpr auto kClosedDeg = HardwareConfig::kServoS1MinAngleDeg;
constexpr auto kOpenDeg = HardwareConfig::kServoS1MaxAngleDeg;
}

ActuatorError GateActuator::begin() {
    if (detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        return ActuatorError::Ok;
    }
    if (!detail::attachPwm(servo_, kPin, detail::kS1PulseRange,
                           detail::s1PulseUs(kClosedDeg), pwmChannel_)) {
        state_ = GateState::Fault;
        targetAngleDeg_ = currentAngleDeg_;
        slewClockStarted_ = false;
        return ActuatorError::HardwareFault;
    }
    currentAngleDeg_ = targetAngleDeg_ = kClosedDeg;
    slewClockStarted_ = false;
    state_ = GateState::Closed;
    return ActuatorError::Ok;
}

void GateActuator::detach() {
    targetAngleDeg_ = currentAngleDeg_;
    slewClockStarted_ = false;
    state_ = detail::detachPwm(servo_, kPin, pwmChannel_) ? GateState::Detached : GateState::Fault;
}

void GateActuator::enterFault() {
    detach();
    state_ = GateState::Fault;
}

ActuatorError GateActuator::commandClose() {
    return commandAngle(kClosedDeg);
}

ActuatorError GateActuator::commandOpen() {
    return commandAngle(kOpenDeg);
}

ActuatorError GateActuator::commandAngle(float targetDeg) {
    if (state_ == GateState::Detached) {
        return ActuatorError::NotInitialized;
    }
    if (state_ == GateState::Fault || !detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        enterFault();
        return ActuatorError::HardwareFault;
    }
    if (!detail::kS1PulseRange.contains(detail::s1PulseUs(targetDeg))) {
        return ActuatorError::AngleOutOfBounds;
    }
    if (targetDeg == targetAngleDeg_) {
        return ActuatorError::Ok;
    }
    if (state_ == GateState::Closing) {
        return ActuatorError::Busy;
    }
    if (!isMoving()) {
        slewClockStarted_ = false;
    }
    targetAngleDeg_ = targetDeg;
    if (targetDeg == currentAngleDeg_) {
        state_ = GateState::Closed;
    } else {
        state_ = targetDeg == kClosedDeg ? GateState::Closing : GateState::Opening;
    }
    return ActuatorError::Ok;
}

void GateActuator::tick(uint32_t nowMs) {
    if (state_ == GateState::Detached || state_ == GateState::Fault) {
        return;
    }
    if (!detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        enterFault();
        return;
    }
    if (!isMoving() || !detail::stepDue(nowMs, lastStepAtMs_, slewClockStarted_)) {
        return;
    }
    const float nextDeg = detail::stepToward(currentAngleDeg_, targetAngleDeg_);
    const int pulseUs = detail::s1PulseUs(nextDeg);
    if (!detail::kS1PulseRange.contains(pulseUs)) {
        enterFault();
        return;
    }
    servo_.writeMicroseconds(pulseUs);
    currentAngleDeg_ = nextDeg;
    if (currentAngleDeg_ == targetAngleDeg_) {
        state_ = targetAngleDeg_ == kClosedDeg ? GateState::Closed : GateState::Open;
    }
}

GateState GateActuator::state() const {
    return state_;
}

float GateActuator::currentAngleDeg() const {
    return currentAngleDeg_;
}

bool GateActuator::isMoving() const {
    return state_ == GateState::Opening || state_ == GateState::Closing;
}

}
```

### SortingActuator.cpp

[File repository](../../code_hardware/src/hardware/SortingActuator.cpp)

```cpp
#include "hardware/SortingActuator.hpp"

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "detail/ServoMotion.hpp"

namespace orange_sorter::hardware {
namespace {
using config::HardwareConfig;
using config::Pins;
using models::TargetBin;

constexpr auto kPin = Pins::kServoGuideS2Pwm;
constexpr auto kStandbyDeg = HardwareConfig::kServoS2ProvisionalW2Deg;
}

ActuatorError SortingActuator::begin() {
    if (detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        return ActuatorError::Ok;
    }
    if (!detail::attachPwm(servo_, kPin, detail::s2PulseRange(),
                           detail::s2PulseUs(kStandbyDeg), pwmChannel_)) {
        targetAngleDeg_ = currentAngleDeg_;
        slewClockStarted_ = false;
        status_ = ActuatorError::HardwareFault;
        return status_;
    }
    currentAngleDeg_ = targetAngleDeg_ = kStandbyDeg;
    slewClockStarted_ = false;
    status_ = ActuatorError::Ok;
    return status_;
}

void SortingActuator::detach() {
    targetAngleDeg_ = currentAngleDeg_;
    slewClockStarted_ = false;
    status_ = detail::detachPwm(servo_, kPin, pwmChannel_)
        ? ActuatorError::NotInitialized
        : ActuatorError::HardwareFault;
}

void SortingActuator::enterFault() {
    detach();
    status_ = ActuatorError::HardwareFault;
}

ActuatorError SortingActuator::commandBin(TargetBin bin) {
    float targetDeg;
    switch (bin) {
        case TargetBin::W1_Mentah: targetDeg = HardwareConfig::kServoS2ProvisionalW1Deg; break;
        case TargetBin::W2_SetengahMatang: targetDeg = kStandbyDeg; break;
        case TargetBin::W3_Matang: targetDeg = HardwareConfig::kServoS2ProvisionalW3Deg; break;
        default: return ActuatorError::AngleOutOfBounds;
    }
    if (status_ != ActuatorError::Ok) {
        return status_;
    }
    if (!detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        enterFault();
        return status_;
    }
    if (!detail::s2PulseRange().contains(detail::s2PulseUs(targetDeg))) {
        return ActuatorError::AngleOutOfBounds;
    }
    if (targetDeg == targetAngleDeg_) {
        return ActuatorError::Ok;
    }
    if (isMoving()) {
        return ActuatorError::Busy;
    }
    targetAngleDeg_ = targetDeg;
    slewClockStarted_ = false;
    return ActuatorError::Ok;
}

ActuatorError SortingActuator::commandStandby() {
    return commandBin(TargetBin::W2_SetengahMatang);
}

void SortingActuator::tick(uint32_t nowMs) {
    if (status_ != ActuatorError::Ok) {
        return;
    }
    if (!detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
        enterFault();
        return;
    }
    if (!isMoving() || !detail::stepDue(nowMs, lastStepAtMs_, slewClockStarted_)) {
        return;
    }
    const float nextDeg = detail::stepToward(currentAngleDeg_, targetAngleDeg_);
    const int pulseUs = detail::s2PulseUs(nextDeg);
    if (!detail::s2PulseRange().contains(pulseUs)) {
        enterFault();
        return;
    }
    servo_.writeMicroseconds(pulseUs);
    currentAngleDeg_ = nextDeg;
}

float SortingActuator::currentAngleDeg() const {
    return currentAngleDeg_;
}

bool SortingActuator::isMoving() const {
    return status_ == ActuatorError::Ok && currentAngleDeg_ != targetAngleDeg_;
}

}
```

### ServoMotion.hpp

[File repository](../../code_hardware/src/hardware/detail/ServoMotion.hpp)

```cpp
#pragma once

#include <Arduino.h>
#include <ESP32Servo.h>
#include <esp32-hal-periman.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "config/SystemConfig.hpp"

namespace orange_sorter::hardware::detail {

using config::HardwareConfig;
using config::SystemConfig;

struct PulseRange {
    int minUs;
    int maxUs;

    bool contains(int pulseUs) const {
        return minUs >= MIN_PULSE_WIDTH && maxUs <= MAX_PULSE_WIDTH &&
               pulseUs >= minUs && pulseUs <= maxUs;
    }
};

inline constexpr PulseRange kS1PulseRange{
    HardwareConfig::kServoS1MinPulseUs, HardwareConfig::kServoS1MaxPulseUs};
inline constexpr PulseRange kS2FullPulseRange{
    HardwareConfig::kServoS2MinPulseUs, HardwareConfig::kServoS2MaxPulseUs};
inline constexpr float kServoScaleDeg = 180.0f;

inline int interpolatePulseUs(PulseRange range, float fraction) {
    return static_cast<int>(std::lround(range.minUs + fraction * (range.maxUs - range.minUs)));
}

inline int s1PulseUs(float mechanicalDeg, bool inverted = HardwareConfig::kServoS1InvertedMount) {
    constexpr float minDeg = HardwareConfig::kServoS1MinAngleDeg;
    constexpr float maxDeg = HardwareConfig::kServoS1MaxAngleDeg;
    static_assert(minDeg < maxDeg);
    if (!(mechanicalDeg >= minDeg && mechanicalDeg <= maxDeg)) {
        return 0;
    }
    const float fraction = (mechanicalDeg - minDeg) / (maxDeg - minDeg);
    return interpolatePulseUs(kS1PulseRange, inverted ? 1.0f - fraction : fraction);
}

inline int s2PulseUs(float mechanicalDeg, bool inverted = HardwareConfig::kServoS2InvertedMount) {
    if (!(mechanicalDeg >= HardwareConfig::kServoS2MinMechAngleDeg &&
          mechanicalDeg <= HardwareConfig::kServoS2MaxMechAngleDeg)) {
        return 0;
    }
    const float servoDeg = HardwareConfig::kServoS2CenterOffsetDeg +
                           (inverted ? -mechanicalDeg : mechanicalDeg);
    if (!(servoDeg >= 0.0f && servoDeg <= kServoScaleDeg)) {
        return 0;
    }
    return interpolatePulseUs(kS2FullPulseRange, servoDeg / kServoScaleDeg);
}

inline PulseRange s2PulseRange() {
    const int lowerAngleUs = s2PulseUs(HardwareConfig::kServoS2MinMechAngleDeg);
    const int upperAngleUs = s2PulseUs(HardwareConfig::kServoS2MaxMechAngleDeg);
    return {std::min(lowerAngleUs, upperAngleUs), std::max(lowerAngleUs, upperAngleUs)};
}

inline int routedChannel(uint8_t pin) {
    return perimanGetPinBus(pin, ESP32_BUS_TYPE_LEDC) ? perimanGetPinBusNum(pin) : -1;
}

inline uint8_t otherActuatorPin(uint8_t pin) {
    return pin == config::Pins::kServoGateS1Pwm
        ? config::Pins::kServoGuideS2Pwm
        : config::Pins::kServoGateS1Pwm;
}

inline bool pwmIsRouted(Servo& servo, uint8_t pin, int channel) {
    return channel >= 0 && servo.attached() && routedChannel(pin) == channel &&
           routedChannel(otherActuatorPin(pin)) != channel;
}

inline bool detachPwm(Servo& servo, uint8_t pin, int& ownedChannel) {
    const int registered = routedChannel(pin);
    if (registered >= 0 && registered != ownedChannel) {
        // A different owner now has this pin. Do not detach its route.
        return false;
    }
    if (servo.attached()) {
        servo.detach();
    } else if (registered >= 0) {
        // The library clears its own flag even when its HAL detach fails.
        ledcDetach(pin);
    }
    if (routedChannel(pin) >= 0) {
        return false;
    }
    ownedChannel = -1;
    return true;
}

inline bool attachPwm(Servo& servo, uint8_t pin, PulseRange range, int initialUs, int& ownedChannel) {
    if (!range.contains(initialUs) || !detachPwm(servo, pin, ownedChannel)) {
        return false;
    }
    const uint8_t otherPin = otherActuatorPin(pin);
    const int otherChannel = routedChannel(otherPin);
    if (otherChannel >= 0) {
        // LEDC can share a channel across pins. A failed detach can leave a
        // route after Servo has released its allocation, so do not allocate yet.
        auto* otherClaim = pwmFactory(otherPin);
        if (!otherClaim || !otherClaim->attached() || otherClaim->getChannel() != otherChannel) {
            return false;
        }
    }
    // The caller exclusively owns the configured pin during this synchronous attach.
    servo.setPeriodHertz(HardwareConfig::kServoPwmFrequencyHz);
    ownedChannel = servo.attach(pin, range.minUs, range.maxUs);
    if (!pwmIsRouted(servo, pin, ownedChannel)) {
        // Any new route on this previously unoccupied pin belongs to this attempt.
        ownedChannel = routedChannel(pin);
        detachPwm(servo, pin, ownedChannel);
        return false;
    }
    servo.writeMicroseconds(initialUs);
    return true;
}

inline bool stepDue(uint32_t nowMs, uint32_t& lastStepAtMs, bool& clockStarted) {
    if (!clockStarted) {
        lastStepAtMs = nowMs;
        clockStarted = true;
        return false;
    }
    if (nowMs - lastStepAtMs < SystemConfig::kServoRampStepIntervalMs) {
        return false;
    }
    lastStepAtMs = nowMs;
    return true;
}

inline float stepToward(float currentDeg, float targetDeg) {
    constexpr float stepDeg = SystemConfig::kServoRampStepDeg;
    const float remainingDeg = targetDeg - currentDeg;
    return std::fabs(remainingDeg) <= stepDeg
        ? targetDeg
        : currentDeg + std::copysign(stepDeg, remainingDeg);
}

}
```

### ServoSmoke.hpp

[File repository](../../code_hardware/test/hardware/ServoSmoke.hpp)

```cpp
#pragma once

#include <Arduino.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <optional>

#include "../../src/hardware/detail/ServoMotion.hpp"
#include "hardware/GateActuator.hpp"
#include "utils/Logger.hpp"

namespace orange_sorter::smoke {

namespace pwm = hardware::detail;
using hardware::ActuatorError;

// Keep manual-angle commands confined to the smoke firmware.
template <typename Actuator>
class ServoSmoke {
public:
    using DriverCommand = std::optional<ActuatorError> (*)(Actuator&, const char*);
    using PulseMapping = int (*)(float);

    ServoSmoke(const char* tag, uint8_t pin, float initialDeg, pwm::PulseRange range,
               const char* manualPrefix, PulseMapping mapPulse)
        : tag_(tag), pin_(pin), initialDeg_(initialDeg), range_(range),
          manualPrefix_(manualPrefix), mapPulse_(mapPulse) {}

    void setup(const char* commands) {
        pinMode(pin_, INPUT);
        Serial.begin(config::SystemConfig::kSerialBaudRate);
        OS_LOG_INFO(tag_, "DISARMED on GPIO %u. %s", static_cast<unsigned>(pin_), commands);
        OS_LOG_WARN(tag_, "Before physical ARM: approved bench procedure, validated Rail B and horn removed.");
    }

    void loop(DriverCommand command) {
        pollCommand(command);
        if (!armed_) {
            return;
        }
        const uint32_t nowMs = millis();
        const bool wasMoving = isMoving();
        if (mode_ == Mode::Driver) {
            driver_.tick(nowMs);
        } else if (pwm::pwmIsRouted(manualServo_, pin_, channel_)) {
            tickManual(nowMs);
        }
        if (!armed_) {
            return;
        }
        if (pwm::routedChannel(pin_) != channel_) {
            OS_LOG_ERROR(tag_, "LEDC route lost. Last requested angle %.1f deg.", currentDeg());
            disarm();
        } else if (wasMoving && !isMoving()) {
            OS_LOG_INFO(tag_, "Final commanded angle %.1f deg. Physical position unverified.", currentDeg());
        }
    }

private:
    enum class Mode { Disarmed, Driver, Calibration };

    bool isMoving() const {
        return mode_ == Mode::Driver ? driver_.isMoving() : manualDeg_ != targetDeg_;
    }

    float currentDeg() const {
        return mode_ == Mode::Driver ? driver_.currentAngleDeg() : manualDeg_;
    }

    void pollCommand(DriverCommand command) {
        if (Serial.available() <= 0) {
            return;
        }
        const char ch = static_cast<char>(Serial.read());
        if (ch == '\r' || ch == '\n') {
            if (tooLong_) {
                OS_LOG_WARN(tag_, "Command discarded: line too long.");
            } else if (length_ > 0) {
                line_[length_] = '\0';
                handleCommand(command);
            }
            length_ = 0;
            tooLong_ = false;
        } else if (length_ + 1 < sizeof(line_) && ch >= ' ' && ch <= '~') {
            line_[length_++] = (ch >= 'a' && ch <= 'z') ? ch - 'a' + 'A' : ch;
        } else {
            tooLong_ = true;
        }
    }

    void handleCommand(DriverCommand command) {
        if (std::strcmp(line_, "DETACH") == 0 || std::strcmp(line_, "STOP") == 0) {
            disarm();
        } else if (std::strcmp(line_, "ARM 0") == 0) {
            arm(Mode::Driver);
        } else if (std::strcmp(line_, "CAL ARM 0") == 0) {
            arm(Mode::Calibration);
        } else if (armed_ && mode_ == Mode::Driver) {
            const auto result = command(driver_, line_);
            if (!result) {
                OS_LOG_WARN(tag_, "Unknown driver command.");
            } else if (*result == ActuatorError::Ok) {
                OS_LOG_INFO(tag_, "%s accepted. Current commanded angle %.1f deg.", line_, currentDeg());
            } else {
                OS_LOG_WARN(tag_, "%s refused (ActuatorError %u).", line_, static_cast<unsigned>(*result));
            }
        } else if (armed_ && mode_ == Mode::Calibration &&
                   std::strncmp(line_, manualPrefix_, std::strlen(manualPrefix_)) == 0) {
            requestManual(line_ + std::strlen(manualPrefix_));
        } else {
            OS_LOG_WARN(tag_, "Command refused in current mode. Use the startup command list.");
        }
    }

    void arm(Mode mode) {
        if (mode_ != Mode::Disarmed) {
            OS_LOG_WARN(tag_, "DETACH before arming or selecting another mode.");
            return;
        }
        mode_ = mode;
        bool ready;
        if (mode == Mode::Driver) {
            ready = driver_.begin() == ActuatorError::Ok;
        } else {
            ready = pwm::attachPwm(manualServo_, pin_, range_, mapPulse_(initialDeg_), channel_);
            manualDeg_ = targetDeg_ = initialDeg_;
            manualClockStarted_ = false;
        }
        if (!ready) {
            OS_LOG_ERROR(tag_, "ARM failed (HardwareFault).");
            disarm();
            return;
        }
        channel_ = pwm::routedChannel(pin_);
        armed_ = true;
        OS_LOG_INFO(tag_, "ARMED in %s mode. Initial commanded angle %.1f deg.",
                    mode == Mode::Driver ? "driver" : "manual calibration", currentDeg());
    }

    void disarm() {
        armed_ = false;
        if (mode_ == Mode::Driver) {
            driver_.detach();
        } else if (mode_ == Mode::Calibration) {
            pwm::detachPwm(manualServo_, pin_, channel_);
            targetDeg_ = manualDeg_;
            manualClockStarted_ = false;
        }
        if (pwm::routedChannel(pin_) >= 0) {
            OS_LOG_ERROR(tag_, "LEDC route still present. Output state unconfirmed. Retry DETACH.");
            return;
        }
        mode_ = Mode::Disarmed;
        channel_ = -1;
        pinMode(pin_, INPUT);
        OS_LOG_INFO(tag_, "DISARMED. GPIO is INPUT.");
    }

    void requestManual(const char* argument) {
        char* end = nullptr;
        errno = 0;
        const float angle = std::strtof(argument, &end);
        const int pulseUs = mapPulse_(angle);
        if (end == argument || *end != '\0' || errno == ERANGE || !range_.contains(pulseUs)) {
            OS_LOG_WARN(tag_, "Invalid manual angle.");
        } else if (angle == targetDeg_) {
            OS_LOG_INFO(tag_, "Manual target already set to %.1f deg.", targetDeg_);
        } else if (isMoving()) {
            OS_LOG_WARN(tag_, "Manual motion busy. Wait or DETACH.");
        } else {
            targetDeg_ = angle;
            manualClockStarted_ = false;
            OS_LOG_INFO(tag_, "Manual target %.1f deg (%d us).", angle, pulseUs);
        }
    }

    void tickManual(uint32_t nowMs) {
        if (!isMoving() || !pwm::stepDue(nowMs, lastManualStepAtMs_, manualClockStarted_)) {
            return;
        }
        const float nextDeg = pwm::stepToward(manualDeg_, targetDeg_);
        const int pulseUs = mapPulse_(nextDeg);
        if (!range_.contains(pulseUs)) {
            OS_LOG_ERROR(tag_, "Manual step would exceed PWM limits.");
            disarm();
            return;
        }
        manualServo_.writeMicroseconds(pulseUs);
        manualDeg_ = nextDeg;
    }

    const char* tag_;
    uint8_t pin_;
    float initialDeg_;
    pwm::PulseRange range_;
    const char* manualPrefix_;
    PulseMapping mapPulse_;
    Actuator driver_;
    Servo manualServo_;
    Mode mode_ = Mode::Disarmed;
    bool armed_ = false;
    int channel_ = -1;
    float manualDeg_ = 0.0f;
    float targetDeg_ = 0.0f;
    uint32_t lastManualStepAtMs_ = 0;
    bool manualClockStarted_ = false;
    char line_[48]{};
    size_t length_ = 0;
    bool tooLong_ = false;
};

}  // namespace orange_sorter::smoke
```
