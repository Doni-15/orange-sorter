#!/usr/bin/env python3
"""Verify the Stage 9 scope, linked evidence, and accepted source comparisons."""

from hashlib import sha256
from pathlib import Path
from urllib.parse import unquote, urlsplit
import difflib
import re
import subprocess
import unicodedata

STAGE = Path(__file__).resolve().parent.parent
ROOT = STAGE.parents[1]
EVIDENCE = STAGE / "evidence"
ARCHIVE = STAGE.parent / "009-stage-08-classification/final"
HARDWARE = ROOT / "code_hardware"
STATUS_DOC = "code_hardware/docs/11-requirements-traceability.md"

def manifest(path):
    return {p: h for h, p in (line.split("  ", 1) for line in path.read_text().splitlines())}

def digest(path):
    return sha256(path.read_bytes()).hexdigest()

def verify_scope():
    archived = manifest(ARCHIVE / "source.sha256")
    accepted = (ARCHIVE / "source-review.md").read_text()
    protected = manifest(EVIDENCE / "protected-before.sha256")
    changed = {p for p, h in protected.items() if not (ROOT / p).exists() or digest(ROOT / p) != h}
    assert STATUS_DOC in changed
    formatting = changed - {STATUS_DOC}
    report = []
    for name in sorted(formatting):
        file = ROOT / name
        if name in archived:
            snippet = re.search(r"^## " + re.escape(file.name) + r"\n.*?^```cpp\n(.*?)^```",
                                accepted, re.M | re.S)
            assert snippet, name
            original = snippet[1]
        else:
            original = subprocess.check_output(["git", "show", f"HEAD:{name}"], cwd=ROOT, text=True)
        current = file.read_text()
        if name == "code_hardware/include/hardware/Display.hpp":
            # Stage 3 modified this header while preserving this declaration.
            # Use its original spelling, then verify the whole result against
            # the exact pre-Stage 9 hash before comparing non-whitespace text.
            signature = r"    DisplayError showSortingSummary\([\s\S]*?\);"
            previous = re.search(signature, original)[0]
            original = re.sub(signature, lambda _: previous, current, count=1)
        assert sha256(original.encode()).hexdigest() == protected[name], name
        assert re.sub(r"\s+", "", original) == re.sub(r"\s+", "", current), name
        report.extend((f"{name}\n", f"Baseline: {protected[name]}\n",
                       f"Working tree: {digest(file)}\n", "Whitespace-only difference.\n",
                       *difflib.unified_diff(original.splitlines(True), current.splitlines(True),
                                             fromfile="Source before Stage 9", tofile="Active working tree"),
                       "\n"))
    (EVIDENCE / "external-format-check.txt").write_text("".join(report))
    archive_delta = {p for p, h in archived.items() if digest(ROOT / p) != h}
    assert archive_delta <= formatting
    print(f"Stage 8A active manifest: {len(archived) - len(archive_delta)}/{len(archived)} byte-identical, "
          f"{len(archive_delta)} external formatting differences verified.")
    print(f"Concurrent formatting outside Stage 9: {len(formatting)} file(s), preserved.")
    added = {
        str(p.relative_to(ROOT)) for prefix in ("include", "src", "test")
        for p in (HARDWARE / prefix).rglob("*")
        if p.is_file() and p.name != "Secrets.hpp" and str(p.relative_to(ROOT)) not in protected
    }
    stage9 = {
        "code_hardware/include/classification/SortingDecision.hpp",
        "code_hardware/src/classification/SortingDecision.cpp",
        "code_hardware/test/native/test_sorting_decision/test_main.cpp",
    }
    assert added == stage9, added
    snapshot = (STAGE / "005-source-review.md").read_text()
    for name in stage9:
        contents = (ROOT / name).read_text()
        assert contents.rstrip() in snapshot, name
        assert all(line == line.rstrip() for line in contents.splitlines()), name
    for prefix in ("src", "include"):
        users = [p for p in (HARDWARE / prefix).rglob("*") if p.is_file() and p.name != "Secrets.hpp"
                 and "mapSortingDecision" in p.read_text(errors="ignore")]
        assert len(users) == 1 and str(users[0].relative_to(ROOT)) in stage9, users
    print(f"{len(protected) - len(changed)} protected files unchanged; Stage 9 source snapshots match with no production caller.")

def verify_runs():
    for domain in ("baseline-native", "baseline-sanitizer"):
        assert "145 test cases: 145 succeeded" in (EVIDENCE / f"{domain}.txt").read_text()
    report = (STAGE / "004-verification-results.md").read_text()
    rows = re.findall(r"^\| ([MG]\d+) \| .* \| (PASS|PENDING_PREREQUISITES) \|$", report, re.M)
    assert len(rows) == len({code for code, _ in rows}) == 13
    assert sum(status == "PASS" for _, status in rows) == 12
    assert ("G03", "PENDING_PREREQUISITES") in rows
    tests = set(re.findall(r"`((?:nine|exhaustive|old_bin|reuse|repeated|metadata)_\w+)`", report))
    assert len(tests) == 6, tests
    for domain in ("native", "sanitizer"):
        log = (EVIDENCE / f"{domain}-output.txt").read_text()
        assert "151 test cases: 151 succeeded" in log
        assert "SORTING_ORACLE combinations=131072 routable=9 rejected=131063 false_rejected=65536 true_rejected=65527" in log
        assert "SORTING_STALE old_bins=256 old_grades=256 pairs=65536 category_partitions=13 combinations=851968" in log
        assert all(f":test_{test}:PASS" in log for test in tests)
    assert "27/27 non-equivalent mutations rejected by assertions, 1 equivalent" in (EVIDENCE / "mutation-output.txt").read_text()
    assert "1 succeeded" in (EVIDENCE / "build-output.txt").read_text()
    print("Baseline, six Stage 9 tests in both logs, exhaustive totals, 12 local PASS scenarios, one pending gate, mutation and build summary matched.")

def anchors(path):
    seen = {}
    for heading in re.findall(r"^#{1,6}\s+(.+?)\s*#*\s*$", path.read_text(), re.M):
        slug = "".join(c for c in heading.lower() if c in " -_" or c.isalnum() or
                       unicodedata.category(c) in ("Mn", "Mc")).replace(" ", "-")
        copies = seen.get(slug, 0)
        seen[slug] = copies + 1
        yield f"{slug}-{copies}" if copies else slug

def verify_links():
    docs = [*STAGE.glob("*.md"), STAGE.parent / "README.md", ROOT / STATUS_DOC]
    count = 0
    for doc in docs:
        for found in re.findall(r"\[[^\]\n]+\]\(([^\s)]+)\)", doc.read_text()):
            url = urlsplit(found)
            if url.scheme or url.netloc:
                continue
            dest = doc.parent / unquote(url.path) if url.path else doc
            assert dest.exists(), (doc, found)
            if url.fragment and dest.suffix == ".md":
                assert unquote(url.fragment) in set(anchors(dest)), (doc, found)
            count += 1
    assert not (STAGE / "final").exists()
    print(f"{count} local links and anchors valid; final/ awaits acceptance.")

if __name__ == "__main__":
    verify_scope()
    verify_runs()
    verify_links()
