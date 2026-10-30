# DESIGN.md — Interface & Behaviour Decisions
**Project:** Multiprocess Search Engine with Persistent Index  
**Team:** Team 01 | Guide: Dr. Sujata C  
**Status legend:** ✅ Agreed | ⚠️ Needs team decision | ❌ Not yet implemented

> This document is the single source of truth for all cross-engine interface decisions.
> It is aligned with the official **Dataset and Database Description** document.
> Every engine owner must read this before writing engine code.

---

## 1. Dataset Overview

The system operates on a consolidated log dataset of **30,000 records** drawn from **15 source datasets**, approximately 2,000 records each.

| # | Source Dataset | # | Source Dataset |
|---|----------------|---|----------------|
| 1 | Android | 9  | Mac |
| 2 | Apache | 10 | OpenSSH |
| 3 | BGL | 11 | OpenStack |
| 4 | Hadoop | 12 | Proxifier |
| 5 | HDFS | 13 | Thunderbird |
| 6 | HealthApp | 14 | Windows |
| 7 | HPC | 15 | Zookeeper |
| 8 | Linux | | |

**Key dataset statistics (from dataset description):**

| Parameter | Value |
|-----------|------:|
| Total records | 30,000 |
| Records with complete timestamps | 20,000 |
| Records with missing/incomplete timestamps | 10,000 |
| Records with a recognized severity category | 16,000 |
| Records without a recognized severity category | 14,000 |

**Files in the repository related to the dataset:**

| File | Purpose |
|------|---------|
| `combined_logs_30000.csv` | Consolidated dataset (12 attributes, all 15 sources) |
| `schema.sql` | MySQL table structure and indexes |
| `database.sql` | Full SQL dump — recreates the `log_analytics` database |
| `prepare_logs.py` | Python preprocessing that consolidated the 15 source datasets |
| `README_dataset.md` | Dataset source documentation |
| `tools/import_csv.py` | Converts CSV → engine TSV format (see §3) |
| `data/logs_full.tsv` | Engine-ready TSV generated from the CSV |

---

## 2. Source Dataset Attributes (CSV / MySQL)

The consolidated CSV and the MySQL `log_analytics.logs` table share the same 12 attributes.

| Attribute | MySQL Type | Description |
|-----------|-----------|-------------|
| `record_id` | `VARCHAR(80)` | Primary key. Format: `"SourceDataset:LineId"` e.g. `"Android:1"`. Not a number. |
| `source_dataset` | `VARCHAR(40)` | Name of the originating dataset, e.g. `"Android"`, `"Apache"`. |
| `source_line_id` | `BIGINT` | Original line number within the source dataset. |
| `event_timestamp` | `DATETIME(6)` | Standardised UTC timestamp. `NULL` when not available. |
| `timestamp_is_complete` | `BOOLEAN` | `TRUE` if the timestamp is suitable for date-and-time filtering. |
| `severity_raw` | `VARCHAR(40)` | Original severity value from the source log (e.g. `"D"`, `"V"`, `"E"`). |
| `severity_category` | `VARCHAR(20)` | Normalised severity (e.g. `"DEBUG"`, `"WARNING"`, `"ERROR"`). Empty for 14,000 HPC/BGL records. |
| `component` | `VARCHAR(255)` | Subsystem that generated the log, e.g. `"WindowManager"`. |
| `content` | `LONGTEXT` | The actual log message. Primary field for keyword searching. |
| `event_id` | `VARCHAR(100)` | Event pattern ID within the source dataset (not globally unique). |
| `event_template` | `LONGTEXT` | Generalised message structure with `<*>` placeholders. |
| `raw_record` | `JSON` | Source-specific attributes preserved as JSON (e.g. PID/TID for Android, node/state for HPC). |

**MySQL indexes defined in `schema.sql`:**

| Index | Columns | Purpose |
|-------|---------|---------|
| Primary Key | `record_id` | Unique record lookup |
| Timestamp index | `event_timestamp` | Time-range queries |
| Composite index | `severity_category`, `event_timestamp` | Combined severity + time queries |
| Source index | `source_dataset` | Per-dataset retrieval |
| Event composite | `source_dataset`, `event_id` | Event-pattern lookup within a source |

---

## 3. Log Record Format — Engine TSV

**Status: ✅ Agreed (established in `common.cpp`)**

The MySQL database is the **authoritative persistent storage**. The C++ engine works from a **derived TSV file** (`data/logs_full.tsv`) exported from the CSV. The TSV is the engine's working format.

All engine log records are stored as **tab-separated values, one record per line**, terminated by `\n`:

```
<id>\t<timestamp>\t<severity>\t<source>\t<message>\n
```

| TSV Field | Type | Maps from CSV | Notes |
|-----------|------|---------------|-------|
| `id` | `uint64` | Row order (1–30000) from CSV | See §4 — `record_id` is a string; we assign a numeric ID |
| `timestamp` | `int64` | `event_timestamp` → Unix epoch seconds | `0` when `event_timestamp` is NULL or empty |
| `severity` | `string` | `severity_category` (normalised) | See §5. Never stored empty — use `UNKNOWN` |
| `source` | `string` | `source_dataset` + `"/"` + `component` | e.g. `"Android/WindowManager"` |
| `message` | `string` | `content` | Must not contain `\t`, `\n`, `\r` |

**Format rules:**
- Every record must end with `\n`. A record missing the trailing newline is **partial/corrupt** and is detected and discarded by E5 recovery.
- No field may contain a tab character. Tabs found in source data are replaced with a space at import time.
- No field may be empty. Missing severity → `UNKNOWN`; missing timestamp → `0`.

---

## 4. Record ID Assignment

**Status: ✅ Agreed**

The MySQL `record_id` is a `VARCHAR(80)` string (`"Android:1"`, `"Apache:1"`, etc.) and cannot be stored directly as a C++ `uint64`. Two ID spaces exist:

### 4.1 Imported dataset records (`logs_full.tsv`)
IDs are the **row position in the CSV** (1 – 30,000), assigned sequentially by `tools/import_csv.py`. These are stable and repeatable as long as the CSV is not reordered.

```
Row 1  → id = 1   (Android:1)
Row 2  → id = 2   (Android:2)
…
Row 30000 → id = 30000 (Zookeeper:~2000)
```

### 4.2 Live producer records (synthetic / concurrent ingestion)
Each concurrent producer gets a dedicated ID range to prevent collisions:

```
id = producer_id × 100,000,000 + sequence_number
```

| Producer ID | ID range |
|-------------|----------|
| 1 | 100,000,001 – 199,999,999 |
| 2 | 200,000,001 – 299,999,999 |
| 3 | 300,000,001 – 399,999,999 |
| … | … |

**Duplicate records:** The dataset description states that repeated log messages may represent separate real events and must not be deleted. The engine retains all records. Query results return every matching record in log-file order.

---

## 5. Severity Values

**Status: ✅ Agreed**

The dataset description defines the normalised severity categories. The engine uses these exact values:

| Engine value | MySQL `severity_category` | Meaning | Records in dataset |
|-------------|--------------------------|---------|-------------------|
| `INFO` | `INFO` | Informational | 10,115 |
| `UNKNOWN` | *(empty)* | No severity in source | 14,000 (HPC, BGL) |
| `WARN` | `WARNING` | Warning (**normalised** — see note) | 2,415 |
| `NOTICE` | `NOTICE` | Between INFO and WARN | 1,405 |
| `ERROR` | `ERROR` | Error | 802 |
| `DEBUG` | `DEBUG` | Debug detail | 650 |
| `FATAL` | `FATAL` | Fatal / unrecoverable | 349 |
| `VERBOSE` | `VERBOSE` | Finer than DEBUG | 257 |
| `SEVERE` | `SEVERE` | Between ERROR and FATAL | 7 |

> [!IMPORTANT]
> **Normalisation:** The MySQL column stores `"WARNING"`. The engine TSV stores `"WARN"`. This conversion is performed at import time in `tools/import_csv.py`. The engine never stores `"WARNING"`. Severity-based filtering is **case-insensitive** — a query for `"warn"` matches `"WARN"`.

**Rules for live producers:**
- Producers must use one of the values in the table above.
- An unrecognised severity is stored as `UNKNOWN`.

---

## 6. Timestamp Handling

**Status: ✅ Agreed**

| Context | Format | Example |
|---------|--------|---------|
| MySQL storage | `DATETIME(6)` UTC | `2005-12-04 04:47:44.000000` |
| CSV `event_timestamp` column | `YYYY-MM-DD HH:MM:SS.ffffff` | `2005-12-04 04:47:44.000000` |
| Engine TSV on-disk | `int64` Unix epoch seconds | `1133667764` |
| HTTP API params `from` / `to` | Decimal epoch string | `?from=1133667764&to=1133754164` |
| Missing / NULL timestamp | Stored as `0` | Android, HPC, BGL rows |

**Rules:**
- All timestamps are treated as UTC. No timezone conversion is performed.
- Time-range filtering (`from_ts`, `to_ts`) applies **only to records with valid timestamps** (`timestamp > 0`). This matches the dataset description: "time-based filtering applies only to records with valid complete timestamps."
- Time-range boundaries are **inclusive**: a record at exactly `from_ts` or `to_ts` is returned.
- Records with `timestamp = 0` are **included** in results unless the client sets `from_ts > 0`, which naturally excludes them.
- The `timestamp_is_complete` CSV field is metadata only; the engine relies on `event_timestamp` being non-empty.

---

## 7. Tokenisation Rules (E2)

**Status: ✅ Agreed (implemented in `common.cpp` → `tokenize()`)**

The content field is the **primary field for keyword-based searching** (per dataset description §6D). Tokenisation rules:

1. Only **alphanumeric characters and underscores** (`[a-zA-Z0-9_]`) form tokens; all other characters are delimiters.
2. Tokens are **lowercased** before indexing and before query matching.
3. The fields concatenated and tokenised for index building are: `message + " " + severity + " " + source`
   - This means `search android` finds all Android-source records.
   - This means `search error` finds all ERROR-severity records as well as records whose message contains "error".

**Examples from real dataset messages:**

| Message content | Tokens produced |
|-----------------|----------------|
| `"mod_jk child workerEnv in error state 6"` | `mod_jk`, `child`, `workerenv`, `in`, `error`, `state`, `6` |
| `"authentication failure; logname= uid=0"` | `authentication`, `failure`, `logname`, `uid`, `0` |
| `"Android/WindowManager"` (source field) | `android`, `windowmanager` |
| `"<*> token=Token{9f4ef63}"` | `token`, `9f4ef63` |

---

## 8. Query Semantics (E3)

**Status: ✅ Agreed**

The engine supports the four search operations defined in the dataset description (§6):

### 8.1 Keyword / term search
- **Single-term** in the current implementation. The `q` HTTP parameter and `Query::term` C++ field take one keyword.
- Matched against the inverted index (exact lowercase token match).
- Multi-term is **not in scope**. If added later, semantics will be **AND** (fewer false positives).

### 8.2 Severity filter
- Optional. Provided via `severity=` (HTTP) or `Query::severity` (C++).
- Matching is **case-insensitive**.
- Absent or empty → all severities returned.
- Maps to the SQL equivalent: `WHERE severity_category = 'ERROR'`

### 8.3 Time-range filter
- Optional. `from=<epoch>` and `to=<epoch>` (HTTP); `Query::from_ts` / `Query::to_ts` (C++).
- Default: `from_ts = 0`, `to_ts = INT64_MAX` (no filter).
- Boundaries are **inclusive**.
- Maps to the SQL equivalent: `WHERE event_timestamp >= X AND event_timestamp < Y`
- Records with `timestamp = 0` are excluded when `from_ts > 0`.

### 8.4 Source filter
- The `source` field (`"Android/WindowManager"`) is **tokenised and indexed** (§7).
- A keyword search for `"android"` or `"windowmanager"` naturally retrieves records from that source.
- A dedicated `source=` HTTP parameter is **not yet implemented** (tracked as D3 in §13).

### 8.5 Result ordering
- Results returned in **log-file order** (physical order in `logs_full.tsv`).
- No additional sort by timestamp or severity.
- Pagination is not implemented.

---

## 9. Index Format — On-Disk Inverted Index (E2)

**Status: ✅ Agreed (implemented in `e2_index.cpp`)**

The engine's inverted index (`data/index_full.tsv`) is a **derived artifact** separate from the MySQL database. It is built from the TSV log file and can always be fully rebuilt from it.

**File format — one posting per line:**
```
<term>\t<record_id>\n
```

**Example:**
```
authentication	14823
authentication	15001
error	199
error	234
windowmanager	1
windowmanager	2
```

**Rules:**
- Multiple lines with the same term are merged into a posting list (`std::set<uint64_t>`) when loaded into memory.
- The index is rebuilt atomically: write to `index.tsv.tmp`, then `MoveFileExA` (Windows) / `rename` (POSIX) to replace the live file.
- The index file must not be edited manually.
- After any recovery operation (E5), the index is always rebuilt from the current log file.

---

## 10. HTTP API Contract (E4)

**Status: ✅ Agreed (implemented in `e4_http.cpp`)**

> ⚠️ `e4_http.cpp` uses POSIX sockets (`<sys/socket.h>`) and **does not work on Windows** in its current form. Gaurav must add Winsock2 support or test via WSL. See §12 (platform notes).

### Endpoint

```
GET /search?q=<term>[&severity=<sev>][&from=<epoch>][&to=<epoch>]
```

### Success — HTTP 200

```json
{
  "count": 2,
  "results": [
    {
      "id": 14823,
      "timestamp": 1133667764,
      "severity": "ERROR",
      "source": "Apache/apache2",
      "message": "mod_jk child workerEnv in error state 6"
    }
  ]
}
```

### Error responses

| Condition | HTTP status | Response body |
|-----------|-------------|---------------|
| Method is not GET | 400 | `{"error":"use GET /search?q=term"}` |
| Path is not `/search?…` | 400 | `{"error":"use GET /search?q=term"}` |
| `q` parameter absent | 400 | `{"error":"missing q"}` |
| Backend / index error | 500 | `{"error":"<message>"}` |
| No results found | 200 | `{"count":0,"results":[]}` |

**Rules:**
- `Content-Type: application/json` on all responses.
- JSON string values escape `"` → `\"` and `\` → `\\`.
- One connection handled at a time (single-threaded, no concurrent requests in current impl).

---

## 11. System Workflow

As described in the dataset description (§7), the multiprocess execution workflow is:

```
User provides search criteria
        ↓
E4: HTTP server receives request, validates parameters
        ↓
E3: Query engine constructs search using inverted index
        ↓
E2: Inverted index maps term → set of record IDs
        ↓
E3: Log file scanned for matching IDs; severity + time filters applied
        ↓
E4: Matching records serialised as JSON and returned to client
```

**Concurrent ingestion path (Week 2):**
```
Multiple producer processes (E1)
        ↓ append records (with file locking)
Shared log file (logs.tsv)
        ↓ IPC signal: "new records available"
Indexer process (E2) — incremental index update
        ↓
E5: Recovery on detected write failures
```

Each producer uses its own ID range (§4.2) to avoid collisions without requiring coordination for ID assignment.

---

## 12. Fault Recovery Guarantees (E5)

**Status: ✅ Agreed (implemented in `e5_recovery.cpp`)**

The `recover` command executes in this order:

1. Read the entire log file into memory.
2. If the last byte is not `\n` → find the last complete `\n` → truncate everything after it. The partial final record is **discarded** (at most one record lost per recovery).
3. Rebuild the inverted index from the sanitised log file.
4. Atomically replace the old index file.

**Guarantees after a successful recover:**
- Every term in the index maps to a complete, parseable record in the log file.
- The log file contains only complete `\n`-terminated records.

**Out of scope (documented limitations):**
- Mid-file corruption — only the last partial record is detected.
- Index-only corruption beyond a stale/missing file.
- Simultaneous recovery runs from multiple processes.

---

## 13. Platform Notes & Action Items

| Item | Status | Owner |
|------|--------|-------|
| Atomic file replace (`MoveFileExA` on Windows, `rename` on POSIX) | ✅ Done | E2 / E5 |
| File locking in E1 on Windows (`LockFileEx` / `UnlockFileEx`) | ❌ Windows fallback in `e1_ingestion.cpp` has **no locking** | **Navya (E1) — Week 2** |
| `fsync` equivalent on Windows in E1 | ❌ Windows fallback skips flush guarantee | **Navya (E1) — Week 2** |
| HTTP server on Windows (Winsock2 / `<winsock2.h>`) | ❌ `serve` exits immediately on Windows | **Gaurav (E4) — Week 5** |
| IPC between producers and indexer | ❌ Not yet implemented | **Gaurav leads — Week 2** |
| Log tailing (live detection of new appended records) | ❌ Not yet implemented | **Navya (E1) — Week 2** |

---

## 14. Open Decisions — Team Must Resolve

| # | Question | Decision | Owner / Week |
|---|----------|----------|-------------|
| D1 | IPC mechanism: named pipes (Windows) vs. UNIX sockets vs. shared memory? | ⬜ | Gaurav — Week 2 |
| D2 | Should `severity=UNKNOWN` in a query return UNKNOWN-severity records? | ⬜ | Anish (E3) — Week 3 |
| D3 | Add a dedicated `source=<dataset>` HTTP filter param? | ⬜ | Anish (E3) — Week 4 |
| D4 | Who defines the labelled evaluation queries for precision/recall (FR-09)? | ⬜ | Anish (E3) — Week 4 |
| D5 | HTTP server: single-threaded or multi-threaded concurrent requests? | ⬜ | Gaurav (E4) — Week 5 |
| D6 | Log tailing: polling interval vs. `ReadDirectoryChangesW` (Windows) / `inotify` (Linux)? | ⬜ | Navya (E1) — Week 2 |

---

## 15. Change Log

| Date | Change | Author |
|------|--------|--------|
| 2026-10-30 | Initial draft created from code analysis and dataset inspection | Navya / Antigravity |
| 2026-10-30 | Aligned with official Dataset and Database Description document; added MySQL schema, dataset stats, source attributes, workflow section | Navya / Antigravity |
