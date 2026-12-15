# Bukti verifikasi lokal Stage 4

12 Desember 2026, WIB. Perintah dijalankan dari `code_hardware/`. Log lengkap sesi lokal ada di `/tmp/orange-stage4.2c3dyf/`. Bagian berikut menyimpan hasil yang dapat dibaca tanpa direktori sementara.

## Baseline

`pio test -e native` (exit 0) dan `pio run -e smoke_06_servo_s1 -e smoke_07_servo_s2` (exit 0), sebelum perubahan source.

```text
---------- native:native/test_size_sensor [PASSED] Took 0.32 seconds ----------

=================================== SUMMARY ===================================
Environment    Test                        Status    Duration
-------------  --------------------------  --------  ------------
native         native/test_color_sensor    PASSED    00:00:00.358
native         native/test_display         PASSED    00:00:00.356
native         native/test_models_compile  PASSED    00:00:00.436
native         native/test_size_sensor     PASSED    00:00:00.318
================= 36 test cases: 36 succeeded in 00:00:01.468 =================

Creating ESP32 image...
Merged 3 ELF sections.
Successfully created ESP32 image.
========================= [SUCCESS] Took 6.94 seconds =========================

Environment        Status    Duration
-----------------  --------  ------------
smoke_06_servo_s1  SUCCESS   00:00:07.081
smoke_07_servo_s2  SUCCESS   00:00:06.939
========================= 2 succeeded in 00:00:14.020 =========================
```

## TDD

`pio test -e native -f native/test_actuators` mengembalikan exit 1 pada stub. Eksekusi langsung `.pio/build/native/program` mengembalikan exit 16. PlatformIO melabeli return nonzero runner Unity sebagai signal; eksekusi langsung membuktikan ringkasan assertion.

```text
test/native/test_actuators/test_main.cpp:25:test_begin_uses_configured_channels_and_initial_setpoints:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:29:test_hardware_attach_failure_neither_writes_nor_initializes:FAIL: Expected 5 Was 0
test/native/test_actuators/test_main.cpp:25:test_attach_without_ledc_route_releases_only_its_own_claim:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_lost_route_stops_motion_without_advancing_the_setpoint:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_detach_while_moving_keeps_other_actuator_operable:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_idle_detach_is_idempotent_and_failed_release_can_be_retried:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_sorting_detach_cancels_idle_or_active_command:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_gate_reaches_both_endpoints_without_overshoot:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_sorting_bins_and_standby_snap_to_exact_targets:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_invalid_bin_cannot_change_current_or_pending_motion:FAIL: Expected 2 Was 1
test/native/test_actuators/test_main.cpp:25:test_gate_close_can_reverse_opening_but_open_cannot_interrupt_close:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_repeated_commands_and_begin_preserve_active_schedule:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_delayed_ticks_do_not_accumulate_slew_steps:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:25:test_slew_interval_survives_millis_rollover:FAIL: Expected 0 Was 4
test/native/test_actuators/test_main.cpp:378:test_mapping_inverts_both_mounts_about_their_midpoints:FAIL: Expected 500 Was 0
test/native/test_actuators/test_main.cpp:390:test_mapping_rejects_out_of_bounds_and_nonfinite_angles:FAIL: Expected 1500 Was 0
19 Tests 16 Failures 0 Ignored
```

Implementasi inti menghasilkan 19/19 GREEN. Review kemudian menambah kasus route tersisa setelah gagal detach. Eksekusi langsung test binary mengembalikan exit 1 sebelum guard, lalu PlatformIO mengembalikan exit 0 dengan 20/20. Tiga skenario smoke pada host menghasilkan 23/23 dengan exit 0.

```text
test/native/test_actuators/test_main.cpp:25:test_failed_gate_detach_does_not_allow_guide_to_reuse_its_live_channel:FAIL: Expected 4 Was 0
20 Tests 1 Failures 0 Ignored
```

## Mutasi

Perintah yang dijalankan.

```sh
python /tmp/orange-stage4.2c3dyf/mutations.py /tmp/orange-stage4.2c3dyf
```

Salinan skrip yang identik ada di [replay_mutations.py](replay_mutations.py). Setelah baseline native PlatformIO menyediakan Unity, jalankan ulang dari `code_hardware/`.

```sh
stage4_mutation_dir=$(mktemp -d /tmp/orange-stage4-replay.XXXXXX)
python ../artifact/004-stage-04-actuators/evidence/replay_mutations.py "$stage4_mutation_dir"
```

Skrip mencetak invokasi `cc` dan `g++`, membangun control dan satu binary per mutasi, memeriksa assertion sasaran, lalu memastikan SHA-256 sumber semula identik. Seluruh compile exit 0. Skrip keseluruhan exit 0. Prefix path temp di bawah diringkas.

```text
control
exit
0
23 Tests 0 Failures 0 Ignored
ignore-registry
exit
3
23 Tests 3 Failures 0 Ignored
variant-ignore-registry/test/native/test_actuators/test_main.cpp:71:test_attach_without_ledc_route_releases_only_its_own_claim:FAIL: Expected 4 Was 0
variant-ignore-registry/test/native/test_actuators/test_main.cpp:71:test_attach_rejects_wrong_ledc_channel:FAIL: Expected 4 Was 0
variant-ignore-registry/test/native/test_actuators/test_main.cpp:526:test_manual_smoke_rejects_invalid_angles_and_slews_to_valid_angle:FAIL: Expected 1 Was 0
reverse-s2
exit
7
23 Tests 7 Failures 0 Ignored
variant-reverse-s2/test/native/test_actuators/test_main.cpp:81:test_detach_while_moving_keeps_other_actuator_operable:FAIL: Expected 1522 Was 1478
variant-reverse-s2/test/native/test_actuators/test_main.cpp:81:test_sorting_bins_and_standby_snap_to_exact_targets:FAIL: Expected 1111 Was 1889
variant-reverse-s2/test/native/test_actuators/test_main.cpp:81:test_invalid_bin_cannot_change_current_or_pending_motion:FAIL: Expected 1889 Was 1111
variant-reverse-s2/test/native/test_actuators/test_main.cpp:81:test_repeated_commands_and_begin_preserve_active_schedule:FAIL: Expected 1478 Was 1522
variant-reverse-s2/test/native/test_actuators/test_main.cpp:451:test_mapping_inverts_both_mounts_about_their_midpoints:FAIL: Expected 1111 Was 1889
variant-reverse-s2/test/native/test_actuators/test_main.cpp:459:test_mapping_rejects_out_of_bounds_and_nonfinite_angles:FAIL: Expected 1078 Was 1922
variant-reverse-s2/test/native/test_actuators/test_main.cpp:81:test_manual_smoke_rejects_invalid_angles_and_slews_to_valid_angle:FAIL: Expected 1478 Was 1522
catch-up
exit
1
23 Tests 1 Failures 0 Ignored
variant-catch-up/test/native/test_actuators/test_main.cpp:418:test_delayed_ticks_do_not_accumulate_slew_steps:FAIL: Expected 4 Was 6
reuse-live-channel
exit
1
23 Tests 1 Failures 0 Ignored
variant-reuse-live-channel/test/native/test_actuators/test_main.cpp:270:test_failed_gate_detach_does_not_allow_guide_to_reuse_its_live_channel:FAIL: Expected 1 Was 2
arm-prefix
exit
1
23 Tests 1 Failures 0 Ignored
variant-arm-prefix/test/native/test_actuators/test_main.cpp:480:test_smoke_setup_and_malformed_arm_commands_leave_gpio_disarmed:FAIL: Expected TRUE Was FALSE
Source hashes unchanged
```

## Regresi akhir

`pio test -e native` (exit 0).

```text

=================================== SUMMARY ===================================
Environment    Test                        Status    Duration
-------------  --------------------------  --------  ------------
native         native/test_actuators       PASSED    00:00:00.264
native         native/test_color_sensor    PASSED    00:00:00.682
native         native/test_display         PASSED    00:00:00.786
native         native/test_models_compile  PASSED    00:00:00.486
native         native/test_size_sensor     PASSED    00:00:00.483
================= 59 test cases: 59 succeeded in 00:00:02.702 =================
```

`pio run -e esp32doit-devkit-v1 -e smoke_06_servo_s1 -e smoke_07_servo_s2` (exit 0).

```text
Merged 3 ELF sections.
Successfully created ESP32 image.
========================= [SUCCESS] Took 2.60 seconds =========================

Environment          Status    Duration
-------------------  --------  ------------
esp32doit-devkit-v1  SUCCESS   00:00:02.607
smoke_06_servo_s1    SUCCESS   00:00:02.665
smoke_07_servo_s2    SUCCESS   00:00:02.596
========================= 3 succeeded in 00:00:07.869 =========================
```

Inspeksi `xtensa-esp32-elf-nm -C --defined-only` pada ELF smoke 06 dan 07 menemukan `GateActuator::begin()/tick()` dan `SortingActuator::begin()/tick()` pada fixture masing-masing. Inspeksi firmware map produksi menunjukkan object driver dibangun. Firmware produksi belum memanggil actuator saat startup.
