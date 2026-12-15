"""Replay archived mutation suite and require real Unity assertion failures for every mutant."""
from collections import Counter
from pathlib import Path
import re
import runpy
import subprocess
import sys

runner = Path(sys.argv[1]).resolve()
real_run = subprocess.run
observations = []


def record_run(args, *positional, **keywords):
    result = real_run(args, *positional, **keywords)
    binary = Path(str(args[0])).name
    if binary.startswith("mut_M"):
        output = (result.stdout or "") + (result.stderr or "")
        summary = re.findall(r"(?m)^(\d+) Tests (\d+) Failures (\d+) Ignored", output)
        valid = len(summary) == 1 and result.returncode > 0 and int(summary[0][1]) == result.returncode
        case_failures = [line.strip() for line in output.splitlines() if ":FAIL:" in line or "[FAILED]" in line]
        observations.append((binary, valid))
        print(f"QA_ORACLE program={binary} exit={result.returncode} unity={summary} assertions={len(case_failures)}", flush=True)
        for line in case_failures:
            print("  " + line, flush=True)
    return result


# Install only an observer around real subprocesses of the archived script.
subprocess.run = record_run
try:
    code = runpy.run_path(str(runner))["main"]()
finally:
    subprocess.run = real_run
counts = Counter(valid for _, valid in observations)
print(f"QA_MUTATION_ASSERTIONS verified={counts[True]} unexpected={counts[False]} archived_runner_exit={code}")
raise SystemExit(0 if code == 0 and counts[True] == 45 and counts[False] == 0 else 1)
