"""Recompile the same host oracle after independent N-02 source mutations."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

evidence = Path(__file__).resolve().parent
source_root = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else evidence.parents[2] / "code_hardware"
worker = source_root / "src/cloud/Esp32NetworkWorker.cpp"
source = worker.read_text()
mutations = {
    "N02-M1 restore_borrowed_primary": (
        "configTime(utcOffsetSec, daylightOffsetSec, st.ntpPrimary, srv2);",
        "configTime(utcOffsetSec, daylightOffsetSec, primary, srv2);",
    ),
    "N02-M2 restore_borrowed_backup": ("srv2 = st.ntpBackup;", "srv2 = backup;"),
    "N02-M3 remove_real_stop": ("            sntp_stop();\n", ""),
    "N02-M4 retain_backup_ip": ("            sntp_setserver(1u, nullptr);\n", ""),
    "N02-M5 overwrite_after_failed_quiescence": (
        "}, nullptr) != ERR_OK) {\n        return false;",
        "}, nullptr) != ERR_OK) {\n        return true;",
    ),
    "N02-M6 retain_warm_completion": (
        "    sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);\n    configTime",
        "    configTime",
    ),
    "N02-M7 publish_during_failed_stop": ("    st.ntpStarted = false;\n", ""),
}

failed = False
with tempfile.TemporaryDirectory(prefix="orange-n02-mutations-", dir="/tmp") as temporary:
    for index, (label, (old, new)) in enumerate(mutations.items()):
        if source.count(old) != 1:
            raise ValueError(f"{label}: source anchor must occur exactly once")
        mutation = Path(temporary) / f"mutation-{index}.cpp"
        mutation.write_text(source.replace(old, new, 1))
        result = subprocess.run(
            ["bash", str(evidence / "n02-run-adapter.sh"), str(source_root)],
            env=dict(os.environ, N02_WORKER_SOURCE=str(mutation), N02_WORK=str(mutation.with_suffix(""))),
            text=True, capture_output=True, timeout=25,
        )
        behavioral_failure = re.search(r"^FAIL N-02 \d+ checks, [1-9]\d* failures$", result.stdout, re.M)
        killed = result.returncode == 1 and behavioral_failure is not None
        print(f"{label}: {'KILLED' if killed else 'INVALID OR SURVIVED'} exit={result.returncode}")
        print(result.stdout.strip())
        if not killed:
            print(result.stderr.strip())
        failed |= not killed
sys.exit(int(failed))
