#!/usr/bin/env python
"""
import_csv.py  --  Convert combined_logs_30000.csv to the TSV format
                   expected by logsearch (E1/E2 engines).

Output TSV format (one record per line, no header):
    id\ttimestamp\tseverity\tsource\tmessage\n

Usage:
    python tools/import_csv.py                          # defaults
    python tools/import_csv.py <input.csv> <output.tsv>

Field mapping decisions (documented for DESIGN.md):
    id           : sequential integer starting at 1 (record_id is a string,
                   not a uint64, so we assign a stable numeric ID by row order)
    timestamp    : Unix epoch (seconds). Parsed from event_timestamp when
                   present (format "YYYY-MM-DD HH:MM:SS.ffffff").
                   Falls back to 0 when the column is empty (Android, HPC, etc.)
    severity     : severity_category column. Empty values -> "UNKNOWN".
                   "WARNING" is normalised to "WARN" to match the rest of the
                   system. "VERBOSE", "NOTICE", "SEVERE" are kept as-is.
    source       : "source_dataset/component"  (e.g. "Android/WindowManager")
                   If component is empty, just source_dataset.
    message      : content column. Tabs and newlines replaced with spaces to
                   keep the TSV format valid (none found in this dataset, but
                   handled defensively).
"""

import csv
import sys
import os
from datetime import datetime, timezone

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------
DEFAULT_INPUT  = os.path.join(os.path.dirname(__file__), "..", "combined_logs_30000.csv")
DEFAULT_OUTPUT = os.path.join(os.path.dirname(__file__), "..", "data", "logs_full.tsv")

SEVERITY_MAP = {
    "WARNING": "WARN",   # normalise to short form used everywhere else
}

def parse_timestamp(raw: str) -> int:
    """Parse 'YYYY-MM-DD HH:MM:SS.ffffff' -> Unix epoch seconds. Returns 0 on failure."""
    raw = raw.strip()
    if not raw:
        return 0
    for fmt in ("%Y-%m-%d %H:%M:%S.%f", "%Y-%m-%d %H:%M:%S"):
        try:
            dt = datetime.strptime(raw, fmt).replace(tzinfo=timezone.utc)
            return int(dt.timestamp())
        except ValueError:
            continue
    return 0

def sanitize(text: str) -> str:
    """Replace chars that would break the single-line TSV format."""
    return text.replace("\t", " ").replace("\n", " ").replace("\r", " ").strip()

def main():
    input_path  = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_INPUT
    output_path = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_OUTPUT

    input_path  = os.path.normpath(input_path)
    output_path = os.path.normpath(output_path)
    os.makedirs(os.path.dirname(output_path), exist_ok=True)

    print(f"Reading  : {input_path}")
    print(f"Writing  : {output_path}")

    total = skipped = 0
    severity_counts: dict[str, int] = {}
    ts_empty_count = 0

    with open(input_path, encoding="utf-8", errors="replace", newline="") as fin, \
         open(output_path, "w", encoding="utf-8", newline="") as fout:

        reader = csv.DictReader(fin)
        for seq, row in enumerate(reader, start=1):
            # --- id ---
            record_id = seq  # stable uint64 from row order

            # --- timestamp ---
            ts = parse_timestamp(row.get("event_timestamp", ""))
            if ts == 0:
                ts_empty_count += 1

            # --- severity ---
            sev_raw = (row.get("severity_category") or "").strip()
            severity = SEVERITY_MAP.get(sev_raw, sev_raw) if sev_raw else "UNKNOWN"

            # --- source ---
            dataset   = sanitize(row.get("source_dataset", "") or "")
            component = sanitize(row.get("component", "") or "")
            source    = f"{dataset}/{component}" if component else dataset

            # --- message ---
            message = sanitize(row.get("content", "") or "")
            if not message:
                skipped += 1
                continue  # skip records with no content

            # write TSV line
            fout.write(f"{record_id}\t{ts}\t{severity}\t{source}\t{message}\n")
            total += 1
            severity_counts[severity] = severity_counts.get(severity, 0) + 1

    print(f"\nDone.")
    print(f"  Records written : {total}")
    print(f"  Records skipped : {skipped}  (empty content)")
    print(f"  Zero timestamps : {ts_empty_count}  (event_timestamp was empty)")
    print(f"\nSeverity breakdown:")
    for sev, count in sorted(severity_counts.items()):
        print(f"  {sev:10s}  {count:6d}")
    print(f"\nOutput: {output_path}")

if __name__ == "__main__":
    main()

