import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

base = Path("code_hardware/src/diagnostics/HardwareDiagnostics.cpp")
runner = Path("artifact/020-independent-qa-remediation/evidence/s01-run.sh")
original = base.read_text()
edits = {
    "inclusive-expiry": (
        "elapsedReached(nowMs, phaseStartedAtMs_, config_.confirmationTimeoutMs)) {",
        "nowMs - phaseStartedAtMs_ > config_.confirmationTimeoutMs) {",
    ),
    "no-prompt-binding": (
        "token[1] != ' ' || !eqIgnoreCase(token + 2, promptCode_) ||",
        "token[1] != ' ' ||",
    ),
    "dispatch-before-abort-scan": (
        "copyStr(pendingLine_, sizeof(pendingLine_), lineBuf_);",
        "submitLine(lineBuf_, nowMs);",
    ),
    "ignore-late-clock": (
        "const bool inputPending = hasPendingSerialInput();\n    nowMs = freshNowMs(nowMs);\n    if (confirmationExpired(nowMs))",
        "const bool inputPending = hasPendingSerialInput();\n    if (confirmationExpired(nowMs))",
    ),
    "step-cycle-with-pending-abort": (
        "        if (!inputDrained || hasPendingSerialInput()) {\n            return;\n        }\n        bool done = false;",
        "        bool done = false;",
    ),
    "no-final-rx-check": (
        "const bool inputPending = hasPendingSerialInput();",
        "const bool inputPending = false;",
    ),
    "no-rx-check-before-close": (
        "            if (hasPendingSerialInput()) {\n                return;\n            }\n            nowMs = freshNowMs(nowMs);",
        "            nowMs = freshNowMs(nowMs);",
    ),
}
with TemporaryDirectory(prefix="orange-s01-mutation-") as tmp:
    failures = 0
    for name, (from_text, to_text) in edits.items():
        if original.count(from_text) != 1:
            raise RuntimeError(f"Non-unique mutation source: {name}")
        variant = Path(tmp) / f"{name}.cpp"
        variant.write_text(original.replace(from_text, to_text))
        result = subprocess.run(["bash", str(runner)], env=dict(os.environ, DIAG_SOURCE=str(variant)),
                                capture_output=True, text=True, timeout=75)
        caught = result.returncode > 0 and " Failures " in result.stdout and ":FAIL:" in result.stdout
        print(f"{name} {'DETECTED' if caught else 'MISSED_OR_ERROR'} EXIT={result.returncode}", flush=True)
        for line in (result.stdout + result.stderr).splitlines():
            if ":FAIL:" in line or not caught:
                print(line, flush=True)
        failures += not caught
    raise SystemExit(int(failures != 0))
