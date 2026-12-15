"""Check baseline hashes, sealed archives, documentation links and secret-file exclusion."""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[3]
ARTIFACT = ROOT / "artifact"
QA = Path(__file__).resolve().parent
FINAL = ARTIFACT / "018-hardware-diagnostics-and-integration-prep/final"


def file_hash(path):
    with path.open("rb") as data:
        return hashlib.file_digest(data, "sha256").hexdigest()


def paths_under(base):
    skip = {".git", ".pio", "__pycache__", ".cache", "Secrets.hpp"}
    for path in base.rglob("*"):
        if path.is_file() and not (skip & set(path.relative_to(base).parts)):
            yield path


def capture_state():
    paths = [ROOT / "AGENTS.md", ROOT / "PROJECT_BASELINE.md"]
    paths.extend(ROOT.glob("*.docx"))
    for product in ("code_hardware", "simulasi_opengl"):
        paths.extend(paths_under(ROOT / product))
    for directory in ARTIFACT.iterdir():
        if directory.is_dir() and directory.name[:3].isdigit() and int(directory.name[:3]) < 19:
            paths.extend(paths_under(directory))
    return "".join(f"{file_hash(path)}  {path.relative_to(ROOT)}\n" for path in sorted(set(paths)))


def read_manifest(manifest):
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if line.strip():
            digest, name = line.split(maxsplit=1)
            yield digest, name.lstrip("*")


def verify(manifest, base, transform=lambda x: x):
    members = list(read_manifest(manifest))
    failures = []
    for digest, name in members:
        path = base / transform(name)
        if path.name == "Secrets.hpp":
            failures.append(f"{name}: excluded credential path")
        elif not path.is_file():
            failures.append(f"{name}: missing")
        elif file_hash(path) != digest:
            failures.append(f"{name}: mismatch")
    return len(members), failures


def print_case(label, result):
    count, failures = result
    print(f"{label}: {count-len(failures)}/{count}")
    for failure in failures:
        print(f"  {failure}")
    return not failures


def check_docs():
    link = re.compile(r"(?<!!)\[[^\n\]]*\]\(([^)\n]+)\)")
    final_docs = sorted(FINAL.rglob("*.md"))
    docs = [*final_docs, ARTIFACT / "README.md", ROOT / "PROJECT_BASELINE.md",
            *sorted((ROOT / "code_hardware/docs").glob("*.md")),
            *sorted((ROOT / "simulasi_opengl/docs").glob("*.md"))]
    for label, sources in (("archive Markdown", final_docs), ("expanded Markdown", docs)):
        count = 0
        broken = set()
        for doc in sources:
            for raw in link.findall(doc.read_text(encoding="utf-8")):
                target = raw.split(' "', 1)[0].strip("<>")
                parsed = urlsplit(target)
                if parsed.scheme or not parsed.path:
                    continue
                count += 1
                target_path = doc.parent / unquote(parsed.path)
                if not target_path.exists():
                    broken.add((str(doc.relative_to(ROOT)), target))
        print(f"{label}: {count} local link occurrences, {len(broken)} distinct missing file targets (anchors not validated)")
        for doc, target in sorted(broken):
            print(f"  {doc} -> {target}")


parser = argparse.ArgumentParser()
parser.add_argument("mode", choices=("before", "after", "archives"))
mode = parser.parse_args().mode
if mode == "before":
    content = capture_state()
    (QA / "protected-baseline.sha256").write_text(content, encoding="utf-8")
    status = subprocess.run(["git", "status", "--short", "--untracked-files=all", "--", ".", ":(exclude)artifact"],
                            cwd=ROOT, check=True, capture_output=True, text=True, timeout=30).stdout
    (QA / "working-tree-before.txt").write_text(status, encoding="utf-8")
    print(f"Protected file entries: {len(content.splitlines())}")
elif mode == "after":
    baseline = (QA / "protected-baseline.sha256").read_text(encoding="utf-8")
    current = capture_state()
    if baseline != current:
        print("Protected file changes:", *sorted(set(current.splitlines()) ^ set(baseline.splitlines())), sep="\n")
        raise SystemExit(1)
    status = subprocess.run(["git", "status", "--short", "--untracked-files=all", "--", ".", ":(exclude)artifact"],
                            cwd=ROOT, check=True, capture_output=True, text=True, timeout=30).stdout
    if status != (QA / "working-tree-before.txt").read_text(encoding="utf-8"):
        print("Git status outside artifact differs from initial state")
        raise SystemExit(1)
    print(f"Protected hashes and git status outside artifact unchanged: {len(current.splitlines())} file entries")
else:
    all_ok = True
    manifests = sorted(ARTIFACT.glob("*/**/final/SHA256SUMS"))
    for manifest in manifests:
        all_ok &= print_case(str(manifest.relative_to(ROOT)), verify(manifest, manifest.parent))
    print(f"Final archive manifests: {len(manifests)}")
    print(f"018 final files including seal: {sum(p.is_file() for p in FINAL.rglob('*'))}")
    source_manifest = FINAL / "evidence/18r3-source.sha256"
    all_ok &= print_case("018 archived source", verify(source_manifest, FINAL / "source"))
    print_case("018 active working tree compared with pre-acceptance manifest", verify(source_manifest, ROOT))
    all_ok &= print_case("018 final evidence", verify(FINAL / "evidence/18r3-evidence.sha256", FINAL / "evidence"))
    prefix = "code_hardware/.pio/build/"
    all_ok &= print_case("018 pre-archive binary manifest mapped to archived binaries",
                         verify(FINAL / "evidence/18r3-binaries.sha256", FINAL / "binaries",
                                lambda x: x.removeprefix(prefix)))
    for manifest in sorted(FINAL.glob("arduino-ino/*/EXPORT_SHA256SUMS.txt")):
        all_ok &= print_case("018 Arduino export", verify(manifest, manifest.parent))
    proof = FINAL / "binaries/build-provenance.md"
    for rel, size, digest in re.findall(r"\]\(([^)]+\.(?:elf|bin))\) \(([\d,]+) B\).*?`([a-f0-9]{64})`", proof.read_text()):
        path = proof.parent / rel
        ok = path.stat().st_size == int(size.replace(",", "")) and file_hash(path) == digest
        print(f"Binary provenance: {rel}: {'OK' if ok else 'FAIL'}")
        all_ok &= ok
    secrets = list(FINAL.rglob("Secrets.hpp"))
    tracked_secret = subprocess.run(["git", "ls-files", "--", ":(glob)**/Secrets.hpp"], cwd=ROOT,
                                    check=True, capture_output=True, text=True, timeout=30).stdout.strip()
    print("Credential path presence archive/tracked:", bool(secrets), bool(tracked_secret))
    check_docs()
    raise SystemExit(0 if all_ok and not secrets and not tracked_secret else 1)
