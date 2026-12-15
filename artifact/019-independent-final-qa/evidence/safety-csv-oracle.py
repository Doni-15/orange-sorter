import csv
import io
import sys
from pathlib import Path

raw = Path(sys.argv[1]).read_bytes()
block = raw.split(b"BEGIN_DIAG_CSV\n", 1)[1].split(b"END_DIAG_CSV\n", 1)[0]
rows = list(csv.reader(io.StringIO(block.decode("utf-8"), newline=""), strict=True))
expected_ids = [f"{i:02d}" for i in range(1, 19)]
expected_ids.insert(12, "12S")
columns_ok = len(rows) == 20 and all(len(row) == 9 for row in rows)
ids_ok = [row[0] for row in rows[1:]] == expected_ids
terminators = block.splitlines(keepends=True)
crlf_ok = all(line.endswith(b"\r\n") for line in terminators)
lf_only_rows = sum(not line.endswith(b"\r\n") for line in terminators)
print(f"PARSED_ROWS={len(rows)} NINE_COLUMNS={columns_ok} TEST_IDS={ids_ok}")
print(f"RFC4180_CRLF={crlf_ok} LF_ONLY_ROWS={lf_only_rows}")
raise SystemExit(0 if columns_ok and ids_ok and crlf_ok else 1)
