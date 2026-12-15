"""Normalize known diagnostic/firmware build timestamp strings in ESP DROM only."""
import re
import runpy
from pathlib import Path
import sys

decode = runpy.run_path(str(Path(__file__).with_name("audit-binary-delta.py")))["decode"]
archive, remap, diagnostic = (Path(arg) for arg in sys.argv[1:4])
stamp = re.compile(
    rb"(Software Info:\n\x00)([0-9]{2}:[0-9]{2}:[0-9]{2})(?=\x00[\w ]{11}\x00)"
    rb"|([A-Z][a-z]{2} +[0-9]{1,2} [0-9]{4} )([0-9]{2}:[0-9]{2}:[0-9]{2})(?=\x00blynk\x00)"
)


def normalized(chunk):
    hits = [tuple(g for g in match.groups() if g is not None) for match in stamp.finditer(chunk)]
    return stamp.sub(lambda m: (m[1] or m[3]) + b"00:00:00", chunk), hits


outstanding = 0
for env in ("esp32doit-devkit-v1", "hardware_diagnostics", "timing_10a", "timing_14_blynk"):
    a = archive / env
    b = (diagnostic if env == "hardware_diagnostics" else remap) / env
    old_header, old = decode(a / "firmware.elf", a / "firmware.bin")
    new_header, new = decode(b / "firmware.elf", b / "firmware.bin")
    first_old, first_new = next(iter(old)), next(iter(new))
    old[first_old], old_hits = normalized(old[first_old])
    new[first_new], new_hits = normalized(new[first_new])
    left = [k for k in old | new if old.get(k) != new.get(k)]
    print(env, "archive stamps:", old_hits, "fresh stamps:", new_hits, "header equal:", old_header == new_header,
          "remaining section differences:", left)
    outstanding += bool(left or old_header != new_header)
print("Residual environment differences after timestamp and path controls:", outstanding)
raise SystemExit(bool(outstanding))
