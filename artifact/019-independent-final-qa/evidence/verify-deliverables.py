"""Verify audit deliverable shape, domain/status values, references and finding totals."""
import csv
from collections import Counter
from pathlib import Path
import re
from urllib.parse import unquote, urlsplit

qa = Path(__file__).resolve().parents[1]
names = ["000-audit-checkpoint.md", "001-independent-qa-report.md", "002-master-requirements-checklist.csv",
         "003-defect-register.md", "004-independent-test-matrix.csv", "005-physical-readiness-checklist.md",
         "006-academic-compliance-checklist.md", "007-resource-and-deployment-review.md", "008-qa-release-verdict.md"]
required = {"ID", "Domain", "Requirement", "Source", "Implementation", "TestMethod", "Expected", "Actual",
            "VerificationDomain", "Status", "Evidence", "Severity", "Blocker", "NextAction"}
statuses = {"PASS", "FAIL", "BLOCKED", "NOT_RUN", "NOT_APPLICABLE"}
domains = {"SOURCE_REVIEW", "NATIVE_TEST", "SANITIZER", "MUTATION", "TARGET_COMPILE", "TARGET_LINK",
           "STATIC_ANALYSIS", "SIMULATION", "PHYSICAL_BENCH", "LIVE_CLOUD", "ACADEMIC_EMPIRICAL"}
for name in names:
    assert (qa / name).stat().st_size > 0, name
for name, expected in ((names[2], 141), (names[4], 35)):
    with (qa / name).open(newline="", encoding="utf-8") as handle:
        reader = csv.DictReader(handle)
        assert required.issubset(reader.fieldnames), (name, reader.fieldnames)
        rows = list(reader)
    assert len(rows) == len({row["ID"] for row in rows}) == expected
    for row in rows:
        assert row["Status"] in statuses and row["VerificationDomain"] in domains, row
        for link in row["Evidence"].split("; "):
            if "." in link and "/" in link:
                assert (qa / link).is_file(), (row["ID"], link)
    print(name, dict(sorted(Counter(row["Status"] for row in rows).items())))

register = (qa / names[3]).read_text(encoding="utf-8")
counts = Counter(re.findall(r"(?m)^\| [A-Z]-\d+ \| (CRITICAL|HIGH|MEDIUM|LOW|INFORMATIONAL) \|", register))
assert counts == {"CRITICAL": 3, "HIGH": 14, "MEDIUM": 8, "LOW": 5}, counts
print("Finding severity", dict(counts))

link_count = 0
for doc in sorted(qa.rglob("*.md")):
    for target in re.findall(r"(?<!!)\[[^\n\]]*\]\(([^)\n]+)\)", doc.read_text(encoding="utf-8")):
        parsed = urlsplit(target)
        if not parsed.scheme and parsed.path:
            assert (doc.parent / unquote(parsed.path)).exists(), (str(doc.relative_to(qa)), target)
            link_count += 1
print("Local Markdown link targets", link_count)
