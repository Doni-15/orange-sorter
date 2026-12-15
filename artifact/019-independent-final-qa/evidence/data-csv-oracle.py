"""Reconcile isolated Serial bytes independently using Python's CSV implementation."""
import csv
import io
from pathlib import Path
import sys

log = Path(sys.argv[1]).read_text()
csv_text = log.split("CSV_BEGIN\n", maxsplit=1)[1].split("CSV_END", maxsplit=1)[0]
rows = list(csv.reader(io.StringIO(csv_text, newline=""), strict=True))
assert len(rows) == 89
sizes = (("KECIL", "55.50", "5.55"), ("SEDANG", "67.50", "6.75"), ("BESAR", "84.50", "8.45"))
maturities = ("MENTAH", "SETENGAH_MATANG", "MATANG")
bins = ("W1_MENTAH", "W2_SETENGAH_MATANG", "W3_MATANG")
angles = ("-35.0", "0.0", "35.0")
grades = ("EKONOMIS", "STANDAR", "PREMIUM")
cycle_id = 0xFFFFFFF5

for sample, row in enumerate(rows, start=1):
    assert len(row) == 24, (sample, len(row))
    assert int(row[0]) == cycle_id
    if sample <= 80:
        assert int(row[2]) == (0xFFFFFF00 + 9 * sample) % 2**32
    assert row[3] == "UPTIME_MS"
    if sample % 5 == 0:
        assert row[1] == ""
        assert row[4] == ("REJECTED" if sample % 10 == 0 else "FAULT")
        assert row[5] == "SENSOR"
        assert row[6:18] == [""] * 12
        assert row[18:21] == ["0", "0", "0"]
        assert row[21:] == ["", "", ""]
    else:
        ripeness = sample % 3
        size_index = sample // 3 % 3
        size_label, diameter_mm, diameter_cm = sizes[size_index]
        assert int(row[1]) == cycle_id
        assert row[4:6] == (["FAULT", "ACTUATOR"] if sample % 4 == 0 else ["SUCCESS", "NONE"])
        assert row[6:13] == [str(1000 + sample), "116", "321", "1000", "99.00", diameter_mm, diameter_cm]
        assert row[13:18] == [
            size_label, maturities[ripeness], grades[size_index] if ripeness == 2 else "NOT_APPLICABLE",
            bins[ripeness], angles[ripeness],
        ]
        assert row[18:] == ["1", "1", "1", "42", "SYNTHETIC", 'audit,"scope" case']
    cycle_id = cycle_id % 0xFFFFFFFF + 1
print("CSV ORACLE PASS: 89 rows × 24 columns; numeric values, labels, wrap and model-version escaping.")
