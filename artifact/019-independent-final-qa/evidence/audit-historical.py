"""Locate preserved objects for prior seal and provenance manifests."""
from functools import lru_cache
import hashlib
from pathlib import Path
import re

qa = Path(__file__).resolve().parents[1]
root = qa.parents[1]
artifact = root / "artifact"
manifests = [path for path in artifact.rglob("*") if path.is_file() and qa not in path.parents and
             (path.suffix == ".sha256" or path.name in {"SHA256SUMS", "EXPORT_SHA256SUMS.txt"})]


@lru_cache(maxsize=None)
def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def candidates(manifest, name):
    relative = Path(name)
    if relative.is_absolute() or relative.name == "Secrets.hpp":
        return ()
    bases = [manifest.parent, root]
    result = []
    stage = artifact / manifest.relative_to(artifact).parts[0]
    if not name.startswith("artifact/") and name.startswith(("code_hardware/", "simulasi_opengl/")):
        if "/.pio/build/" in name:
            tail = name.split("/.pio/build/", 1)[1]
            result.extend(final / "binaries" / tail for final in stage.rglob("final"))
        else:
            bases = [*(final / "source" for final in stage.rglob("final")), *bases]
    if name.startswith("artifact/"):
        result.extend(final / "evidence" / relative.name for final in stage.rglob("final"))
    result = [*(base / relative for base in bases), *result]
    return tuple(dict.fromkeys(p for p in result if p.is_file() and p.name != "Secrets.hpp"))


print("Inventory: exact hashes matched against preserved file locations; unresolved rows can refer to historical worktree versions.")
total = exact = unexpected_seals = 0
for manifest in sorted(manifests):
    rows = 0
    counts = dict(match=0, changed=0, absent=0, malformed=0)
    canonical = manifest.name in {"SHA256SUMS", "EXPORT_SHA256SUMS.txt"}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        rows += 1
        match = re.fullmatch(r"([0-9a-fA-F]{64})\s+\*?(.+)", line)
        if not match:
            counts["malformed"] += 1
            continue
        expected, name = match.groups()
        if canonical:
            path = manifest.parent / name
            paths = (path,) if path.is_file() and path.name != "Secrets.hpp" else ()
        else:
            paths = candidates(manifest, name)
        if any(digest(p) == expected.lower() for p in paths):
            counts["match"] += 1
        elif paths:
            counts["changed"] += 1
            if canonical:
                print(f"    MISMATCH {name}")
        else:
            counts["absent"] += 1
            if canonical:
                print(f"    MISSING {name}")
    print(manifest.relative_to(root), rows, counts)
    if canonical and rows != counts["match"]:
        unexpected_seals += 1
    exact += counts["match"]
    total += rows
print(f"MANIFESTS={len(manifests)} EXACT_ROWS={exact}/{total} FAILED_SEALS={unexpected_seals}")
raise SystemExit(bool(unexpected_seals))
