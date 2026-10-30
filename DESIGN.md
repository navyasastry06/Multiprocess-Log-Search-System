# DESIGN.md — Interface & Behaviour Decisions
**Project:** Multiprocess Search Engine with Persistent Index  
**Team:** Team 01 | Guide: Dr. Sujata C  
**Status:** ✅ Agreed / ⚠️ Needs team decision / 📌 Recorded from code

> This document is the single source of truth for all cross-engine interface decisions.
> Update it when the team makes a new decision. Every engine owner must read this before writing their engine code.

---

## 1. Log Record Format (TSV)

**Status: ✅ Agreed (established in `common.cpp`)**

All log records are stored on disk as **tab-separated values, one record per line**, terminated by `\n`.

```
<id>\t<timestamp>\t<severity>\t<source>\t<message>\n
```

| Field | Type | Notes |
|-------|------|-------|
| `id` | `uint64` | Unique across all producers. See §4 for assignment rules. |
| `timestamp` | `int64` | Unix epoch seconds (UTC). `0` means unknown/missing. |
| `severity` | `string` | One of the values in §3. Never empty — use `UNKNOWN` if missing. |
| `source` | `string` | `"dataset/component"` format, e.g. `"Android/WindowManager"`. |
| `message` | `string` | The log content. Must not contain `\t`, `\n`, or `\r`. |

**Rules:**
- A `\n` at the end of each line is **mandatory**. A record not ending with `\n` is considered **partial/corrupt** (E5 detects and discards these).
- The `message` field may contain any printable characters except tab and newline. If importing from a source that contains them, replace with a space.
- Fields must not be empty except `timestamp` (which defaults to `0`).

---

## 2. Timestamp Format

**Status: ✅ Agreed (decided from dataset analysis)**

| Context | Format | Example |
|---------|--------|---------|
| On-disk storage | `int64` Unix epoch seconds (UTC) | `1133667764` |
| CSV import (`event_timestamp` column) | `YYYY-MM-DD HH:MM:SS.ffffff` | `2005-12-04 04:47:44.000000` |
| HTTP API (`from` / `to` query params) | Unix epoch seconds as decimal string | `?from=1133667764&to=1133754164` |
| Missing timestamp | Store as `0` | Android, HPC rows in dataset |

**Rules:**
- All timestamps are UTC. No timezone conversion is performed.
- Records with `timestamp = 0` **are included** in query results unless the client specifies a time-range filter. A `from_ts > 0` filter will naturally exclude them.
- Time-range boundaries are **inclusive**: a record at exactly `from_ts` or `to_ts` is returned.

---

## 3. Severity Values

**Status: ✅ Agreed (normalised during CSV import)**

The canonical severity values accepted and stored by the system are:

| Value | Meaning | From dataset? |
|-------|---------|--------------|
| `INFO` | Informational | ✅ |
| `WARN` | Warning (normalised from `WARNING`) | ✅ |
| `ERROR` | Error | ✅ |
| `FATAL` | Fatal / unrecoverable | ✅ |
| `DEBUG` | Debug-level detail | ✅ |
| `VERBOSE` | More detailed than DEBUG | ✅ |
| `NOTICE` | Between INFO and WARN | ✅ |
| `SEVERE` | Between ERROR and FATAL | ✅ |
| `UNKNOWN` | No severity in source data | ✅ (14,000 HPC/BGL rows) |

**Rules:**
- Severity matching in queries is **case-insensitive** (`lower()` applied to both sides).
- `WARNING` is normalised to `WARN` at import time (done in `tools/import_csv.py`). The engine never stores `WARNING`.
- Producers generating synthetic records may use any value from the table above.
- An unrecognised severity from a live producer is stored as `UNKNOWN`.

---

## 4. Record ID Assignment

**Status: ✅ Agreed (established in `e1_ingestion.cpp`)**

Record IDs are `uint64` values. Different producers must not produce overlapping IDs.

**Scheme:**
```
id = producer_id × 100,000,000 + sequence_number
```

| Producer ID | ID range |
|-------------|----------|
| 1 | 100000001 – 199999999 |
| 2 | 200000001 – 299999999 |
| 3 | 300000001 – 399999999 |
| … | … |

**For the real dataset (`logs_full.tsv`):** IDs are sequential integers (1 – 30000) assigned by row order during import. These are stable and repeatable.

**Duplicate IDs:** Last-write-wins in the index. The log file is append-only so the first occurrence is physically earlier. Query results return **all** matching records including duplicates (deduplication is not implemented in the current scope).

---

## 5. Tokenisation Rules

**Status: ✅ Agreed (implemented in `common.cpp` → `tokenize()`)**

Tokenisation splits a string into indexable terms using these rules:

1. Only **alphanumeric characters and underscores** (`[a-z0-9_]`) form tokens.
2. All tokens are **lowercased** before indexing and before query matching.
3. Punctuation, spaces, slashes, colons, braces, `<*>` templates — all act as delimiters and are discarded.
4. The following fields are concatenated and tokenised together for indexing:  
   `message + " " + severity + " " + source`  
   This means a search for `"android"` will match records from the Android source dataset.

**Examples:**

| Input | Tokens produced |
|-------|----------------|
| `"Disk read failed!"` | `disk`, `read`, `failed` |
| `"mod_jk child workerEnv"` | `mod_jk`, `child`, `workerenv` |
| `"ERROR"` | `error` |
| `"Android/WindowManager"` | `android`, `windowmanager` |
| `"appwtoken = Token{9f4ef63}"` | `appwtoken`, `token`, `9f4ef63` |

---

## 6. Query Semantics

**Status: ✅ Agreed**

### 6.1 Term search
- **Single-term only** in the current implementation. The `q` parameter takes one term.
- Multi-term support (AND/OR) is **not in scope for the current implementation**. If needed in a future iteration, the default will be **AND** (stricter, fewer false positives).
- The term is matched against the inverted index (exact token match after lowercasing).

### 6.2 Severity filter
- Optional. When provided via `severity=` (HTTP) or `q.severity` (C++ API), only records whose severity matches are returned.
- Matching is **case-insensitive**.
- An empty or absent severity filter returns records of **all** severities.

### 6.3 Time-range filter
- Optional. `from=<epoch>` and `to=<epoch>` in HTTP; `q.from_ts` / `q.to_ts` in C++ API.
- Default: `from_ts = 0`, `to_ts = INT64_MAX` (no filter).
- Boundaries are **inclusive**.
- Records with `timestamp = 0` are included unless `from_ts > 0`.

### 6.4 Result ordering
- Results are returned in **log-file order** (the order records appear in `logs.tsv`).
- No additional sorting by timestamp or severity is applied in the current implementation.
- Pagination is not implemented.

---

## 7. Index Format (On-Disk)

**Status: ✅ Agreed (implemented in `e2_index.cpp`)**

The index file (`index.tsv`) stores one posting per line:

```
<term>\t<record_id>\n
```

Example:
```
error	100000001
error	200000001
disk	100000001
```

**Rules:**
- Multiple lines with the same term are merged into a posting list when loaded.
- The index is a **derived artifact** — it can always be rebuilt from the log file using `recover`.
- Atomic replacement uses a `.tmp` file + `MoveFileExA` (Windows) / `rename` (POSIX).
- The index file must not be edited manually.

---

## 8. HTTP API Contract

**Status: ✅ Agreed (implemented in `e4_http.cpp`)**

> ⚠️ Note: `e4_http.cpp` uses POSIX sockets and **does not work on Windows** yet. Gaurav must implement Winsock2 support or test via WSL. See §11.

### Endpoint

```
GET /search?q=<term>[&severity=<sev>][&from=<epoch>][&to=<epoch>]
```

### Success response — HTTP 200

```json
{
  "count": 3,
  "results": [
    { "id": 100000001, "timestamp": 1700000000, "severity": "ERROR",
      "source": "producer-1", "message": "disk read error sample 0" }
  ]
}
```

### Error responses

| Condition | HTTP status | Body |
|-----------|-------------|------|
| Not a GET request | 400 | `{"error":"use GET /search?q=term"}` |
| Path is not `/search?...` | 400 | `{"error":"use GET /search?q=term"}` |
| `q` parameter absent | 400 | `{"error":"missing q"}` |
| Backend error (e.g. index missing) | 500 | `{"error":"<message>"}` |
| No results found | 200 | `{"count":0,"results":[]}` |

**Rules:**
- All responses have `Content-Type: application/json`.
- Special characters in string fields are escaped (`"` → `\"`, `\` → `\\`).
- Newlines in field values are stripped (not expected after sanitization at import).
- One request is handled at a time (no concurrency in the current HTTP server).

---

## 9. IPC Design

**Status: ⚠️ Needs implementation (Week 2)**

The PRD requires IPC between producers and the indexer. The following decisions are **proposed** and must be confirmed by the team before Week 2 implementation:

| Decision | Proposed | Agreed? |
|----------|----------|---------|
| IPC mechanism | Named pipe (Windows) / UNIX domain socket | ⚠️ Team to decide |
| Signal from producer → indexer | "new records available, re-index" | ⚠️ |
| Indexer acknowledgement | Optional ACK or fire-and-forget | ⚠️ |
| Producer shutdown handshake | Producers send `DONE` signal | ⚠️ |

For Week 1, producers write directly to the log file. IPC is not yet active.

---

## 10. Fault Recovery Guarantees

**Status: ✅ Agreed (implemented in `e5_recovery.cpp`)**

The `recover` command does the following in order:

1. Read the entire log file into memory.
2. If the last byte is not `\n`, find the last complete `\n` and truncate everything after it. The partial final record is **discarded**.
3. Rebuild the inverted index from the (now complete) log file.
4. Atomically replace the old index file.

**Guarantees:**
- After a successful `recover`, every term in the index maps to a complete, parseable record in the log file.
- The log file contains only complete `\n`-terminated records.
- At most one record (the partial last one) is lost per recovery run.

**Not covered (out of scope for this project):**
- Mid-file corruption (only the last partial record is detected).
- Index corruption beyond a stale/missing index file.
- Multiple simultaneous recovery runs.

---

## 11. Platform Notes

| Item | Status | Owner |
|------|--------|-------|
| File atomic replace (`MoveFileExA`) | ✅ Done | E2 / E5 |
| File locking in E1 (Windows `LockFileEx`) | ❌ Not yet done — fallback has no locking | **Navya (E1)** |
| HTTP server on Windows (Winsock2) | ❌ `serve` command exits immediately on Windows | **Gaurav (E4)** |
| `fsync` / flush on Windows for E1 | ❌ Windows fallback skips `fsync` | **Navya (E1)** |

---

## 12. Open Decisions (Team to Resolve)

Fill in the "Decision" column and delete these rows once agreed.

| # | Question | Decision | By whom / when |
|---|----------|----------|----------------|
| D1 | IPC mechanism: named pipes vs. sockets vs. shared memory? | ⬜ | Gaurav, Week 2 |
| D2 | Should `search` with `severity=UNKNOWN` return UNKNOWN-severity records? | ⬜ | Anish (E3), Week 3 |
| D3 | Should source-component be searchable separately? e.g. `source=Android` filter | ⬜ | Anish (E3), Week 4 |
| D4 | Labelled evaluation queries for precision/recall — who defines expected results? | ⬜ | Anish (E3), Week 4 |
| D5 | HTTP server: handle concurrent requests (threads) or single-threaded? | ⬜ | Gaurav (E4), Week 5 |
| D6 | Log tailing: polling interval vs. inotify/ReadDirectoryChanges? | ⬜ | Navya (E1), Week 2 |

---

## 13. Change Log

| Date | Change | Author |
|------|--------|--------|
| 2026-10-30 | Initial draft created from code analysis and dataset inspection | Navya / Antigravity |

