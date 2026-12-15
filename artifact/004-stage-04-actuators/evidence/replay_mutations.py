from pathlib import Path
from hashlib import sha256
import shlex
import shutil
import subprocess
import sys

firmware = Path.cwd()
logs = Path(sys.argv[1])
sources = [
    "src/hardware/GateActuator.cpp",
    "src/hardware/SortingActuator.cpp",
    "src/hardware/detail/ServoMotion.hpp",
    "test/hardware/ServoSmoke.hpp",
    "test/native/test_actuators/test_main.cpp",
]
original_hashes = {name: sha256((firmware / name).read_bytes()).digest() for name in sources}
suite = "test/native/test_actuators/test_main.cpp"
helper = "src/hardware/detail/ServoMotion.hpp"
smoke = "test/hardware/ServoSmoke.hpp"
unity = firmware / ".pio/libdeps/native/Unity/src"
unity_obj = logs / "unity.o"
variants = [
    ("control", "", "", "", ""),
    ("ignore-registry", helper,
     "if (!pwmIsRouted(servo, pin, ownedChannel)) {",
     "if (ownedChannel < 0 || !servo.attached()) {",
     "test_attach_without_ledc_route_releases_only_its_own_claim"),
    ("reverse-s2", helper, "(inverted ? -mechanicalDeg : mechanicalDeg)",
     "(inverted ? mechanicalDeg : -mechanicalDeg)",
     "test_mapping_inverts_both_mounts_about_their_midpoints"),
    ("catch-up", helper, "lastStepAtMs = nowMs;\n    return true;",
     "lastStepAtMs += SystemConfig::kServoRampStepIntervalMs;\n    return true;",
     "test_delayed_ticks_do_not_accumulate_slew_steps"),
    ("reuse-live-channel", helper, "if (otherChannel >= 0) {",
     "if (false && otherChannel >= 0) {",
     "test_failed_gate_detach_does_not_allow_guide_to_reuse_its_live_channel"),
    ("arm-prefix", smoke, 'std::strcmp(line_, "ARM 0") == 0',
     'std::strncmp(line_, "ARM 0", 5) == 0',
     "test_smoke_setup_and_malformed_arm_commands_leave_gpio_disarmed"),
]
cc = ["cc", "-I", str(unity), "-c", str(unity / "unity.c"), "-o", str(unity_obj)]
print("+", shlex.join(cc), flush=True)
subprocess.run(cc, check=True)
for name, path, old, new, expected in variants:
    variant = logs / ("variant-" + name)
    for src in sources:
        dst = variant / src
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(firmware / src, dst)
    if path:
        target = variant / path
        original = target.read_text()
        assert original.count(old) == 1, (name, original.count(old))
        target.write_text(original.replace(old, new))
    exe = variant / "actuator-tests"
    cmd = [
        "g++", "-std=c++17", "-Wall", "-Wextra",
        "-I", str(firmware / "include"),
        "-I", str(firmware / "test/native/support"),
        "-I", str(unity),
        str(variant / sources[0]), str(variant / sources[1]),
        str(variant / suite), str(unity_obj), "-o", str(exe),
    ]
    print("+", shlex.join(cmd), flush=True)
    subprocess.run(cmd, check=True)
    print("+", exe, flush=True)
    proc = subprocess.run([str(exe)], capture_output=True, text=True)
    (logs / (name + ".log")).write_text(proc.stdout + proc.stderr)
    failures = [line for line in proc.stdout.splitlines() if ":FAIL:" in line]
    summary = [line for line in proc.stdout.splitlines() if "Tests " in line and "Failures" in line]
    print(name, "exit", proc.returncode, *summary, *failures, sep="\n", flush=True)
    if name == "control":
        assert proc.returncode == 0 and not failures
    else:
        assert proc.returncode > 0 and any(expected in failure for failure in failures)
assert all(sha256((firmware / name).read_bytes()).digest() == digest
           for name, digest in original_hashes.items())
print("Source hashes unchanged")
