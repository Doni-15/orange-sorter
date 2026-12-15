"""Independently check actual storage size, address alignment and call-site depth."""
from pathlib import Path
import hashlib
import re
import subprocess
import sys


def invoke(*args):
    return subprocess.run(args, check=True, text=True, capture_output=True, timeout=20).stdout


xtensa, *paths = map(Path, sys.argv[1:])
invalid = 0
for elf in paths:
    nm = invoke(str(xtensa) + "-nm", "-S", "-C", str(elf))
    addr, size = (int(value, 16) for value in re.search(
        r"^([a-f0-9]+) ([a-f0-9]+) [bB] .*::gWorkerStack$", nm, re.M
    ).groups())
    start, length = (int(value, 16) for value in re.search(
        r"^([a-f0-9]+) ([a-f0-9]+) [tT] .*::Esp32NetworkWorker::start\(", nm, re.M
    ).groups())
    listing = invoke(str(xtensa) + "-objdump", "-dC",
                     f"--start-address={start:#x}", f"--stop-address={start+length:#x}", str(elf))
    lines = listing.splitlines()
    call = next(i for i, line in enumerate(lines) if re.search(r"\bcall8\b.*<xTaskCreateStaticPinnedToCore>", line))
    assigned_depth = [line.strip() for line in lines[:call] if re.search(r"\s+a12,", line)]
    final_write = assigned_depth[-1]
    if "l32r" in final_write:
        literal = re.search(r"\(([a-f0-9]+)(?:\s|\))", final_write)
        depth = int(literal[1], 16)
    elif shift := re.search(r"\bslli\s+a12, a12, ([0-9]+)", final_write):
        literal = re.search(r"\bmovi(?:\.n)?\s+a12, (0x[0-9a-f]+|[0-9]+)", assigned_depth[-2])
        depth = int(literal[1], 0) << int(shift[1])
    else:
        literal = re.search(r"\bmovi(?:\.n)?\s+a12, (0x[0-9a-f]+|[0-9]+)", final_write)
        depth = int(literal[1], 0)
    with elf.open("rb") as firmware:
        print(f"{elf}: sha256={hashlib.file_digest(firmware, 'sha256').hexdigest()}")
    print(f"storage={size} B, depth={depth} B, 16-byte aligned={addr % 16 == 0}")
    print(final_write)
    print(lines[call].strip())
    passes = size == depth == 6144 and addr % 16 == 0
    print("N-01 PASS" if passes else "N-01 FAIL: storage/depth/ABI alignment violates intended allocation")
    invalid += not passes
raise SystemExit(bool(invalid))
