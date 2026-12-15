#!/usr/bin/env python3
"""Use installed Unity and isolated C++ copies for Stage 10B remediation fault mutations."""

from pathlib import Path
import os
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[3] / "code_hardware"
UNITY = ROOT / ".pio/libdeps/native/Unity/src"
CORE = Path("src/application/OrangeSorter.cpp")
SOURCES = (
    "src/application/ClassificationAdmission.cpp", "src/application/CooperativeAcquisition.cpp",
    "src/application/FruitPresenceTracker.cpp", "src/application/UltrasonicSampler.cpp",
    "src/calibration/ColorCalibration.cpp", "src/calibration/Ec01Diameter.cpp",
    "src/classification/MeasurementValidation.cpp", "src/classification/RuleBaselineClassifier.cpp",
    "src/classification/SortingDecision.cpp", "src/hardware/ColorSensor.cpp",
    "src/hardware/GateActuator.cpp", "src/hardware/SizeSensor.cpp", "src/hardware/SortingActuator.cpp",
    "test/native/test_sorting_fsm/test_main.cpp",
)
MUTATIONS = (
    # --- 18 baseline Stage 10B non-equivalent mutations ---
    ("skip selected bin", "io_->guide.commandBin(cycle_.route->targetBin)", "io_->guide.commandBin(kStandby)"),
    ("skip S2 settling", "reached(millis(), stateSinceMs_, policy.guideSettleMs) && fruitLive(millis())", "fruitLive(millis())"),
    ("permit restart without rehome consent", "permission.hardwareFault || !permission.rehome ||",
     "permission.hardwareFault ||"),
    ("ignore gate clearance before close", "exitAtMs_ && emptyLive(now) && permission.gatePathClear &&",
     "exitAtMs_ && emptyLive(now) &&"),
    ("ignore downstream clearance before standby",
     "permission.downstreamClear && emptyLive(now) && reached(now, stateSinceMs_, policy.closedAllowanceMs + policy.downstreamClearanceMs)",
     "emptyLive(now) && reached(now, stateSinceMs_, policy.closedAllowanceMs + policy.downstreamClearanceMs)"),
    ("discard cancelled slew by detaching", "io_->gate.holdCommand();", "io_->gate.detach();"),
    ("permit reissued attempt identity",
     "(lastAttemptId_ && (*cycle_.attemptId == lastAttemptId_ || *cycle_.attemptId - lastAttemptId_ > kComparableMs))", "false"),
    ("skip release marker", "if (!io_->tracker.authorizeExit(cycle_.cycleId, millis())) {", "if (false) {"),
    ("ignore late exit sample at boundary", "return reached(now, stateSinceMs_, io_->policy.releaseTimeoutMs);",
     "return now - stateSinceMs_ > io_->policy.releaseTimeoutMs;"),
    ("ignore model version revocation", "std::strcmp(version, cycle_.route->modelVersion) == 0 &&", ""),
    ("retain expired acquisition resource",
     "if (!hold.allowsWire() || gap == TickTiming::Overrun || reached(entryNow, stateSinceMs_, kDrainWindowMs)) { p.abandon(p.context);",
     "if (false) { p.abandon(p.context);"),
    ("allow duplicate completion", "outcome_ = cycle_; } cycle_ = {};", "outcome_ = cycle_; }"),
    ("ignore slow classifier error",
     "const CycleReason fault = classifyFaultReason(permission, stateDeadlineReached(returnedAt), late, false);",
     "const CycleReason fault = classifyFaultReason(permission, stateDeadlineReached(returnedAt), false, false);"),
    ("accept cross-attempt timestamps",
     "*result->startedAtMs - attemptBeganAtMs_ <= attemptAdmittedAtMs_ - attemptBeganAtMs_ &&", ""),
    ("detect timeout only before acquisition return",
     "const CycleReason fault = classifyFaultReason( currentPermission, stateDeadlineReached(returnedAt), pollTiming != TickTiming::Healthy, false);",
     "const CycleReason fault = classifyFaultReason( currentPermission, false, pollTiming != TickTiming::Healthy, false);"),
    ("forget commanded open when the PWM returns late",
     "cycle_.commandedOpen |= opened; if (!checkMotionWindow()) { return; }",
     "if (!checkMotionWindow()) { return; } cycle_.commandedOpen |= opened;"),
    ("attach during expired rehome",
     "const bool classifierReady = io_->classifier.isReady(); if (!checkMotionWindow()) {",
     "const bool classifierReady = io_->classifier.isReady(); if (false) {"),
    ("trust permission cached before readiness",
     "(rehoming && !permission.rehome) || (needsGateClear && !permission.gatePathClear) || (needsDownstreamClear && !permission.downstreamClear)",
     "false"),

    # --- 14 new remediation mutations (C1-C3, I1-I5, Opsi 1 Additive, M1, M5) ---
    ("I5.1 skip gateClearanceMs delay after late exit",
     "&& reached(now, *exitAtMs_, policy.gateClearanceMs)", ""),
    ("I5.2 bypass pending outcome backpressure in begin()",
     "if (running_ || outcome_ || !inputsValid()) {", "if (running_ || !inputsValid()) {"),
    ("Opsi1 drop closedAllowanceMs in WaitingClearance",
     "reached(now, stateSinceMs_, policy.closedAllowanceMs + policy.downstreamClearanceMs)",
     "reached(now, stateSinceMs_, policy.downstreamClearanceMs)"),
    ("Opsi1 drop downstreamClearanceMs in Rehome::Guide",
     "reached(now, stateSinceMs_, io_->policy.closedAllowanceMs + io_->policy.downstreamClearanceMs)",
     "reached(now, stateSinceMs_, io_->policy.closedAllowanceMs)"),
    ("Opsi1 weaken additive policy check in validPolicy()",
     "p.downstreamClearanceMs < p.motionTimeoutMs - p.closedAllowanceMs;",
     "p.downstreamClearanceMs < p.motionTimeoutMs;"),
    ("C1 FruitDetected lost interlock enters Hold instead of Fault",
     "case SystemState::FruitDetected: { if (!gateClosed() || !guideAt(kStandby)) { finish(CycleDisposition::Fault, CycleReason::Interlock, now);",
     "case SystemState::FruitDetected: { if (!gateClosed() || !guideAt(kStandby)) { finish(CycleDisposition::Rejected, CycleReason::Presence, now);"),
    ("C2 active rehome permission loss enters Hold instead of Fault",
     "finish(rehomeCanHold() ? CycleDisposition::Rejected : CycleDisposition::Fault, CycleReason::Interlock, now);",
     "finish(CycleDisposition::Rejected, CycleReason::Interlock, now);"),
    ("C2 active rehome arrival enters Hold instead of Fault",
     "finish(rehomeCanHold() ? CycleDisposition::Rejected : CycleDisposition::Fault, rehomeCanHold() ? CycleReason::StartupOccupied : CycleReason::Presence, now);",
     "finish(CycleDisposition::Rejected, CycleReason::StartupOccupied, now);"),
    ("C3 Classifying Tick 2 skips checkMotionWindow before reject",
     "const bool ready = decisionReady(); if (!checkMotionWindow()) { break; } if (!ready) { finish(CycleDisposition::Rejected, CycleReason::Classification, millis());",
     "const bool ready = decisionReady(); if (!ready) { finish(CycleDisposition::Rejected, CycleReason::Classification, millis());"),
    ("I2 omit stateSinceMs_ reset on Gate -> GateClosing",
     "rehome_ = Rehome::GateClosing; stateSinceMs_ = millis();",
     "rehome_ = Rehome::GateClosing;"),
    ("I3 skip validated wire hold check in Fault drain",
     "if (!hold.allowsWire() || gap == TickTiming::Overrun ||",
     "if (gap == TickTiming::Overrun ||"),
    ("I4 drop guideCommandDeg before checkMotionWindow in advanceGuide",
     "if (!returning && io_->guide.isReady()) { cycle_.guideCommandDeg = io_->guide.currentAngleDeg(); }",
     ""),
    ("M1 omit fail-fast !gate.isMoving() in advanceGate",
     "} else if (!io_->gate.isMoving()) { finish(CycleDisposition::Fault, CycleReason::Actuator, now); }",
     "}"),
    ("M5 weaken Measuring guide standby check to !isMoving",
     "case SystemState::Measuring: { if (!gateClosed() || !guideAt(kStandby)) {",
     "case SystemState::Measuring: { if (!gateClosed() || !io_->guide.isReady() || io_->guide.isMoving()) {"),

    # --- 4 Pass-2 review mutations (unexpectedEmpty route loss, rehomeCanHold GateState::Fault, Measuring/Fault-drain Overrun abandon) ---
    ("Pass2-Imp1 unexpectedEmpty ignores lost S1/S2 route",
     "const bool holdSafe = gateClosed() && io_->guide.isReady();",
     "const bool holdSafe = true;"),
    ("Pass2-Imp2 rehomeCanHold treats GateState::Fault as Detached",
     "const bool gateSafe = io_->gate.state() == GateState::Detached || gateClosed();",
     "const bool gateSafe = !io_->gate.isReady() || gateClosed();"),
    ("Pass2-Imp3a omit immediate abandon on Measuring gap Overrun",
     "if (gap == TickTiming::Overrun && p.active(p.context)) { p.abandon(p.context); }",
     ""),
    ("Pass2-Imp3b omit immediate abandon on Measuring poll Overrun",
     "if (pollTiming == TickTiming::Overrun && p.active(p.context)) { p.abandon(p.context); }",
     ""),
    ("Pass2-Imp3c omit post-poll Fault-drain Overrun abandon",
     "if (p.active(p.context) && timing_.finish(micros(), heldColor, measurementHold()) == TickTiming::Overrun) { p.abandon(p.context); }",
     ""),
)


def run():
    with TemporaryDirectory(prefix="orange-fsm-rem-mutations-") as folder:
        scratch = Path(folder)
        for directory in ("include", "src", "test/native"):
            shutil.copytree(ROOT / directory, scratch / directory, ignore=shutil.ignore_patterns("Secrets.hpp"))
        cxx = os.environ.get("CXX", "g++")
        flags = [cxx, "-std=c++17", "-O1", "-Wall", "-Wextra",
                 "-DORANGE_SORTER_NATIVE_FSM_TEST=1", "-DORANGE_SORTER_NATIVE_CLASSIFICATION_TEST=1",
                 "-DORANGE_SORTER_MUTATION_QUICK=1", "-Iinclude", "-Itest/native/support", f"-I{UNITY}"]
        obj = []
        for i, src in enumerate((*SOURCES, str(UNITY / "unity.c"))):
            path = f"shared_{i}.o"
            subprocess.run([*flags, "-c", src, "-o", path], cwd=scratch, check=True)
            obj.append(path)
        target = scratch / CORE
        original = target.read_text()

        def execute():
            build = subprocess.run([*flags, str(CORE), *obj, "-o", "probe"], cwd=scratch,
                                   capture_output=True, text=True)
            if build.returncode:
                raise SystemExit(f"Compile failure is not a detected mutation:\n{build.stderr}")
            return subprocess.run(["./probe"], cwd=scratch, capture_output=True, text=True)

        control = execute()
        if control.returncode:
            raise SystemExit(control.stdout + control.stderr)
        print(f"Isolated control: {next(line for line in control.stdout.splitlines() if 'Tests ' in line)}",
              flush=True)
        print("Test subset excludes full sequence/endurance runs. Actual integration and remediation tests included.", flush=True)
        caught = 0
        for name, before, after in MUTATIONS:
            pattern = r"\s+".join(re.escape(word) for word in before.split())
            content, count = re.subn(pattern, lambda _: after, original)
            if count != 1:
                raise SystemExit(f"{name}: expected one site, found {count}")
            try:
                target.write_text(content)
                result = execute()
            finally:
                target.write_text(original)
            failures = [line for line in result.stdout.splitlines() if ":FAIL:" in line]
            success = bool(failures and result.returncode)
            caught += success
            print(f"{name}: {'detected' if success else 'SURVIVED'} exit={result.returncode}", flush=True)
            for line in failures[:5]:
                print(f"  {line}", flush=True)
            if len(failures) > 5:
                print(f"  ... (+{len(failures) - 5} more failures)", flush=True)
        print(f"{caught}/{len(MUTATIONS)} non-equivalent mutations detected.", flush=True)
        return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    raise SystemExit(run())
