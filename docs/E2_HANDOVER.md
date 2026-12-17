> **Note:** This handover guide documents the E2 inverted-index engine's internal design. Downstream E3/E4 details in Section 1 predate live PostgreSQL/Supabase search, Winsock2 HTTP server support, and E4 security; see the root [README.md](../README.md) for current build, API, and system documentation.

# Developer Handover Guide: E2 Persistent Inverted Indexing Engine

This technical handover document provides an exhaustive, source-verified reference for the **E2 Persistent Inverted Indexing Engine** in the Multiprocess Log Search System. It is designed for engineers integrating E2 with the **E3 Query Processing Engine** or maintaining downstream components.

---

## 1. Project Overview and Architecture

The **Multiprocess Log Search System** is a local log-processing framework written in standard C++17. The system decouples log ingestion, indexing, and retrieval across independent OS processes that communicate via shared disk storage, OS-level file locking, and Inter-Process Communication (IPC) signaling.

```mermaid
flowchart LR
    E1["E1: Producers (Ingestion)"] -->|"Locked Append + Flush"| LogFile["Log File (logs.tsv)"]
    E1 -.->|"Named Event (Windows)"| E2["E2: Indexing Engine"]
    LogFile -->|"Shared Lock Read"| E2
    E2 -->|"Atomic Replace"| Index["Inverted Index (index.tsv)"]
    E2 -->|"Atomic Replace"| Checkpoint["Checkpoint (index.tsv.checkpoint)"]
    Index -->|"Read Postings"| E3["E3: Query Processor"]
    LogFile -->|"Fetch Raw Lines"| E3
    E3 -->|"Query Matches"| Results["Search Results (CLI / HTTP)"]
    E5["E5: Recovery Engine"] -.->|"Truncate Torn Records"| LogFile
    E5 -.->|"Trigger Rebuild"| E2
```

### Component Responsibilities

1. **E1 — Log Ingestion (`e1_ingestion.hpp`, `e1_ingestion.cpp`)**:
   - Multiple producer processes generate log events concurrently.
   - Serializes log records into tab-separated values (TSV) terminated by a newline (`\n`).
   - Acquires an exclusive OS-level write lock (`LockFileEx` with `LOCKFILE_EXCLUSIVE_LOCK` on Windows, `flock` with `LOCK_EX` on POSIX) on the target log file.
   - Appends records to the end of the file, flushes buffers to disk (`FlushFileBuffers` / `fsync`), releases the lock, and signals downstream consumers via a Windows Named Event (on Windows) or stubbed notification (on POSIX). Ingestion uses serialized, locked appends with durable flushes rather than atomic filesystem transactions.

2. **E2 — Inverted Index Construction and Maintenance (`e2_index.hpp`, `e2_index.cpp`)**:
   - Maintains an on-disk inverted index mapping normalized terms to sets of log record IDs.
   - Provides both full reconstruction (`build_index()`) and incremental synchronization (`update_index()`).
   - Enforces crash consistency using atomic file replacement (`MoveFileExA` / `rename`) and durable checkpoints (`CHECKPOINT_V2`).
   - Protects index state with exclusive index lockfiles (`index.tsv.lock`) and coordinates shared log access against E1 writers using non-blocking shared locks with bounded exponential backoff.
   - Employs 64-bit FNV-1a checksums and log-prefix fingerprints to detect accidental data corruption or in-place byte modifications.

3. **E3 — Query Processing and Search (`e3_query.hpp`, `e3_query.cpp`)**:
   - Loads the inverted index into an in-memory `InvertedIndex` map via `load_index()`.
   - Normalizes search terms (case-folding) and retrieves candidate record IDs in $\mathcal{O}(\log |\Sigma|)$ time.
   - Scans the underlying log file to resolve candidate record IDs into complete `LogRecord` structures, applying optional severity and timestamp filters.
   - Does **not** read or parse the checkpoint file; checkpoint state is managed exclusively by E2.

4. **E4 — HTTP/API Functionality (`e4_http.hpp`, `e4_http.cpp`)**:
   - Hosts a POSIX socket-based HTTP microserver exposing `GET /search?q=<term>&severity=<sev>&from=<ts>&to=<ts>`.
   - Delegates query execution to E3 and serializes matching records into JSON format.

5. **E5 — Recovery Engine (`e5_recovery.hpp`, `e5_recovery.cpp`)**:
   - Inspects the log file for torn or non-newline-terminated trailing writes caused by abrupt system crashes or power failures.
   - Truncates torn log tails back to the last complete newline byte boundary using an atomic replacement file (`log_path + ".recover.tmp"`).
   - Re-indexes the sanitized log from byte 0 via `build_index()`.

### Shared Data Structures

All components share core definitions in `common.hpp`:

- `LogRecord`:
  ```cpp
  struct LogRecord {
      std::uint64_t id{};
      std::int64_t timestamp{};
      std::string severity;
      std::string source;
      std::string message;
  };
  ```
- `Query`:
  ```cpp
  struct Query {
      std::string term;
      std::string severity;
      std::int64_t from_ts = 0;
      std::int64_t to_ts = INT64_MAX;
  };
  ```

---

## 2. E2 Implementation: How It Works

### The `InvertedIndex` Data Structure

The public inverted index type is defined in `include/logsearch/e2_index.hpp`:

```cpp
namespace ls {
    using InvertedIndex = std::map<std::string, std::set<unsigned long long>>;
}
```

#### Why `std::map<std::string, std::set<unsigned long long>>`?
1. **Deterministic Lexicographical Order**:
   - `std::map` is an ordered associative container (typically implemented as a self-balancing binary search tree) that stores keys in strict weak ordering.
   - `std::set` stores unique record IDs in ascending numerical order.
   - This ensures that serializing the index to disk produces a strictly deterministic, byte-reproducible TSV representation. Two independent index builds from the same log input produce identical file contents, sizes, and FNV-1a checksums.
2. **Automatic Record ID Deduplication**:
   - `std::set::insert()` is idempotent: inserting the same record ID multiple times takes $\mathcal{O}(\log k)$ and introduces no duplicates.
3. **Interface Compatibility**:
   - Preserving the public type alias `InvertedIndex` maintains interface and source compatibility with existing E3 and E5 call sites without requiring refactoring of function signatures.

### Tokenization and Normalization Pipeline

The tokenization logic is located in `src/common.cpp`:

```cpp
std::vector<std::string> tokenize(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '_') {
            cur.push_back(static_cast<char>(std::tolower(c)));
        } else if (!cur.empty()) {
            out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
```

1. **Character Classification**:
   - Each character `c` is cast to `unsigned char` before testing.
   - A character is classified as a token constituent if `std::isalnum(c)` evaluates to non-zero or if `c == '_'`.
   - Alphanumeric classification via `std::isalnum()` is determined by the active C locale (in the default `"C"` locale, this corresponds to ASCII `0–9`, `A–Z`, `a–z`). It is not an explicit regex `[a-z0-9_]`.
   - Underscores (`_`) are explicitly checked and retained to preserve compound identifiers, error constants, and source names (e.g., `disk_io`, `failure_code_99`, `producer_1`).
2. **Case Folding vs. Tokenization**:
   - In `tokenize()`, constituent characters are converted to lowercase via `static_cast<char>(std::tolower(c))`.
   - Any character for which `std::isalnum(c) || c == '_'` is false (including whitespace, tabs, punctuation, slashes, brackets, colons) acts as a token delimiter, terminating the current token.
   - In contrast, the standalone `lower()` helper performs character-by-character lowercase conversion **without splitting on delimiters or stripping punctuation**.

### Per-Record Deduplication

Before inserting tokens into the global `InvertedIndex`, E2 normalizes and deduplicates tokens for each individual record in `src/e2_index.cpp`:

```cpp
std::vector<std::string> normalize_and_dedup_terms(const LogRecord& r) {
    std::vector<std::string> terms = tokenize(r.message + " " + r.severity + " " + r.source);
    std::sort(terms.begin(), terms.end());
    terms.erase(std::unique(terms.begin(), terms.end()), terms.end());
    return terms;
}
```

- **Compound Indexing**: The input string concatenates `r.message`, `r.severity`, and `r.source`.
- **Why Index Severity and Source?**
  Indexing `severity` (e.g., `ERROR`, `WARN`, `INFO`) and `source` (e.g., `auth`, `kernel`, `api`) allows queries such as `search logs.tsv index.tsv error` or `search logs.tsv index.tsv api` to utilize the inverted index directly without special-case scanning or secondary indices.
- **Deduplication**: `std::sort` followed by `std::unique` and `erase` eliminates duplicates within a single record in $\mathcal{O}(M \log M)$ time, where $M$ is the number of tokens in the record.

### Worked Example

Consider the following TSV record:
```text
101	1794873600	ERROR	api	disk read issue detected
```

1. **Concatenated String**:
   ```text
   "disk read issue detected ERROR api"
   ```
2. **Tokens Extracted**:
   `"disk"`, `"read"`, `"issue"`, `"detected"`, `"error"`, `"api"`
3. **Normalized & Deduplicated Tokens**:
   `"api"`, `"detected"`, `"disk"`, `"error"`, `"issue"`, `"read"`
4. **Postings Inserted into `idx`**:
   - `"api"` $\to \{101\}$
   - `"detected"` $\to \{101\}$
   - `"disk"` $\to \{101\}$
   - `"error"` $\to \{101\}$
   - `"issue"` $\to \{101\}$
   - `"read"` $\to \{101\}$

Notice that `"error"` is indexed as a searchable term even though it originated in the `severity` field.

### Index Serialization and Deserialization

#### Serialization (`write_index_file`)
- The index is written to a temporary staging file: `path + ".tmp"`.
- Each posting is formatted as:
  ```text
  <term>\t<record_id>\n
  ```
- Output buffering aggregates lines into 64 KB chunks (`chunk.reserve(65536)`).
- Chunks are flushed to disk via `FlushFileBuffers(hFile)` on Windows or `fsync(fd)` on POSIX.
- Once durably persisted, the staging file atomically replaces the destination file via `atomic_replace_file()`.

#### Deserialization (`load_index`)
- Reads the file line by line using binary mode.
- Parses lines on the first tab delimiter: `line.find('\t')`.
- Strictly validates the record ID with `parse_uint64_strict()`. Any record ID containing trailing characters, negative signs, or integer overflow is rejected.
- Retains existing map entries (merge behavior), allowing callers to pre-populate or incrementally merge indices.

---

## 3. E1 and E2 Integration

The interaction between E1 and E2 defines how real-time log ingestion synchronizes with index construction.

### Sequence of Operations

```mermaid
sequenceDiagram
    autonumber
    participant Producer as E1: Producer
    participant Log as Log File (logs.tsv)
    participant IPC as Win32 Event / IPC
    participant Indexer as E2: Indexer
    participant Index as Index File (index.tsv)
    participant CP as Checkpoint (index.tsv.checkpoint)

    Producer->>Log: Open file with shared read/write access
    Producer->>Log: Acquire exclusive lock (LockFileEx LOCKFILE_EXCLUSIVE_LOCK)
    Producer->>Log: Seek to EOF & Write serialized TSV record
    Producer->>Log: Flush buffers to disk (FlushFileBuffers)
    Producer->>Log: Release exclusive lock & Close handle
    Producer->>IPC: Signal Named Event (Local\LogSearch_NewRecords_Event on Windows)

    Note over Indexer: Indexer awoken by event or polling loop
    Indexer->>Index: Acquire exclusive index lock (index.tsv.lock)
    Indexer->>CP: Load & validate CHECKPOINT_V2 structure
    Indexer->>Index: Verify index file size and FNV-1a checksum

    loop Snapshot Retry Loop (Up to 5 total attempts: 1 initial attempt + 4 subsequent retries)
        Indexer->>Log: Acquire non-blocking shared lock (LockFileEx LOCKFILE_FAIL_IMMEDIATELY)
        alt Shared Lock Acquisition Fails (Lock Busy)
            Note over Indexer: Release failed lock guard.<br/>Attempts 0..3: Sleep 5, 10, 20, 40 ms (max 75 ms accumulated) & retry.<br/>Attempt 4: No sleep; fail immediately with lock error.
        else Shared Lock Acquired
            Indexer->>Log: Verify log size >= cp.log_offset
            Indexer->>Log: Verify log prefix fingerprint up to cp.log_offset
            Indexer->>Log: Locate last complete newline (last_nl_offset)
            Indexer->>Log: Compute initial FNV-1a fingerprint up to last_nl_offset
            Indexer->>Index: Load current index postings into memory
            Indexer->>Log: Seek to cp.log_offset and read newly appended complete records
            Indexer->>Log: Re-compute final FNV-1a fingerprint up to last_nl_offset
            alt Fingerprint matches (Snapshot Valid)
                Note over Indexer: Keep shared lock held! Break retry loop.
            else Fingerprint mismatch (Log Mutated)
                Note over Indexer: Release shared lock.<br/>Sleep 5, 10, 20, 40, 80 ms (80 ms after 5th attempt).<br/>Retry exhausted: build_index_locked fails; update_index falls back to full rebuild.
            end
        end
    end

    Indexer->>Index: Write index.tsv.tmp, flush, atomic replace
    Indexer->>CP: Write checkpoint.tmp, flush, atomic replace
    Note over Indexer: Release shared log lock and exclusive index lock
```

### Protocol Details

1. **Serialized Record Format**:
   ```text
   <id>\t<timestamp>\t<severity>\t<source>\t<message>\n
   ```
2. **Record ID Generation Formula and Preconditions**:
   In `generate_records()` (`backend/src/e1_ingestion.cpp`), IDs are partitioned using a 1-based sequence number for the zero-based loop index $i \in [0, \text{count})$:
   $$\text{id} = (\text{producer\_id} \times 100\,000\,000) + (i + 1)$$
   The first record generated has $\text{id} = (\text{producer\_id} \times 10^8) + 1$.
   Non-overlapping ID ranges across producers require the following caller preconditions:
   - Distinct, non-negative `producer_id` values.
   - No more than 100,000,000 records generated per producer ($\text{count} \le 100\,000\,000$). If a producer generates more than $100\,000\,000$ records, the sequence number spills over into the subsequent producer's partition.
   - Values remaining within the supported unsigned 64-bit integer range (`UINT64_MAX`), which constrains valid `producer_id` values.
   > [!IMPORTANT]
   > The current `generate_records()` implementation does not validate these constraints (it does not check for negative `producer_id`, counts exceeding $10^8$, or integer overflow). Uniqueness is therefore contingent on callers adhering to these preconditions, rather than being unconditionally guaranteed by the function.
3. **Mutual Exclusion, Lock Contention, and Snapshot Retry Policy**:
   - **E1**: Holds an exclusive OS-level lock on the log file during append (`LOCKFILE_EXCLUSIVE_LOCK` on Windows, `flock` with `LOCK_EX` on POSIX).
   - **E2**: Holds a non-blocking shared lock on the log file (`LogSharedLockGuard`) during index updates (`LOCKFILE_FAIL_IMMEDIATELY` on Windows, `flock` with `LOCK_SH | LOCK_NB` on POSIX).
   - Both `build_index_locked()` and `update_index()` use a bounded retry loop with a maximum of **5 total attempts** (one initial attempt `attempt = 0`, plus four subsequent attempts `attempt = 1, 2, 3, 4`). The engine strictly distinguishes two retry scenarios:
     - **Shared-Lock Acquisition Failure** (E1 exclusive lock held or OS lock busy):
       - E2 immediately releases the failed lock guard (`log_lock.reset()`).
       - If `attempt + 1 < MAX_RETRIES` (attempts 0, 1, 2, 3), E2 sleeps for `backoff_ms` (5 ms, 10 ms, 20 ms, and 40 ms), doubles `backoff_ms` (capped at 80 ms), and retries.
       - After the fifth failed attempt (`attempt = 4`), `attempt + 1 < MAX_RETRIES` evaluates to false, so **no sleep occurs**. E2 immediately terminates, returning `false` with error `"failed to acquire shared lock on log file after retries: " + log_path`.
       - Maximum accumulated sleep across lock-contention retries: $5 + 10 + 20 + 40 = 75\text{ ms}$.
     - **Snapshot Fingerprint Mismatch** (Concurrent write mutated log content during read):
       - E2 releases the shared lock (`log_lock.reset()`).
       - Unconditionally sleeps for `backoff_ms` (5 ms, 10 ms, 20 ms, 40 ms, and 80 ms) after attempts 0, 1, 2, 3, and 4.
       - The 80 ms sleep occurs after the fifth and final attempt (`attempt = 4`); it does not produce a sixth attempt because the loop condition `attempt < MAX_RETRIES` terminates.
     - **Behavior After Retry Exhaustion**:
       - In `build_index_locked()`: returns `false` with a snapshot-consistency failure error (`"failed to establish a consistent log snapshot after multiple attempts (boundary consistency failure)"`).
       - In `update_index()`: abandons incremental updating and falls back to `build_index_locked()` for a full rebuild.
4. **IPC Notification Mechanism**:
   - **Windows**: Uses a Win32 Named Event: `"Local\\LogSearch_NewRecords_Event"`.
     - E1 triggers the event via `notify_records_available()` using `CreateEventA()` and `SetEvent()`.
     - E2 awaits this event via `wait_for_records_notification()` or `poll_and_update()` using `WaitForSingleObject()`.
   - **POSIX**: In the current codebase, `notify_records_available()` and `wait_for_records_notification()` are non-functional stubs that return `true`. Under `__unix__`, `poll_and_update()` relies on periodic sleep via `::usleep(wait_time * 1000)`. POSIX does not implement a named event.
5. **Notification vs. Source of Truth**:
   - On Windows, the IPC event is an advisory wakeup hint to avoid busy-waiting.
   - The **durable source of truth** is always the log file on disk and `CHECKPOINT_V2`. If a notification is missed, delayed, or running on POSIX where events are stubbed, E2's byte-offset comparison (`last_nl_offset > cp.log_offset`) reliably identifies unindexed data.
6. **Incomplete Line Handling**:
   - `find_last_newline_offset()` checks if the final byte of the log is `\n`.
   - If not (torn append in progress), it scans backwards in 4 KB chunks to locate the last complete newline byte.
   - E2 processes records strictly up to `last_nl_offset`. Any trailing bytes beyond this offset remain untouched until completed with a newline.

---

## 4. E2 and E3 Integration Contract

E3 relies on the index generated by E2 to accelerate queries while maintaining minimal memory overhead.

### Query Execution Flow (`search_logs`)

```cpp
std::vector<LogRecord> search_logs(const std::string& log_path,
                                   const std::string& index_path,
                                   const Query& q,
                                   std::string& error);
```

1. **Load Index**:
   E3 invokes `ls::load_index(index_path, idx, error)`. If the index cannot be loaded, it returns an empty result set and populates `error`.
   - **Full Index In-Memory Footprint**: `load_index()` deserializes every entry in `index.tsv` into `InvertedIndex idx`. Therefore, memory usage is dominated by holding the complete index in memory:
     $$\text{Memory}_{\text{index}} = \mathcal{O}(\text{Postings}_{\text{total}} + |\Sigma|)$$
2. **Case Normalization**:
   The query term is converted to lowercase: `std::string term = lower(q.term)`.
   > [!IMPORTANT]
   > `lower()` converts characters to lowercase but **does not split on delimiters or tokenize**. The query interface expects `q.term` to be a **single searchable token**. Passing multi-word phrases (e.g. `"disk failure"`) or punctuation will not match individual indexed tokens in `idx`.
3. **Lookup Candidate IDs**:
   ```cpp
   auto it = idx.find(lower(q.term));
   if (it == idx.end()) return {};
   const std::set<unsigned long long>& ids = it->second;
   ```
   If the term is not in the index, E3 returns immediately **without opening or scanning the log file**. Candidate ID lookup is $\mathcal{O}(\log |\Sigma|)$ and creates a zero-copy reference to the posting set.
4. **Log Record Resolution**:
   E3 opens `log_path` with an `std::ifstream`, reads line by line, parses each record via `parse_record()`, and tests membership:
   ```cpp
   if (ids.find(r.id) == ids.end()) continue;
   ```
5. **Secondary Filters**:
   If candidate ID matches:
   - Severity check: `!q.severity.empty() && lower(r.severity) != lower(q.severity)`
   - Timestamp range: `r.timestamp < q.from_ts || r.timestamp > q.to_ts`
   Matching records are stored in `std::vector<LogRecord> results` ($\mathcal{O}(R_{\text{matching}} \cdot L_{\text{record}})$ memory).
6. **No Checkpoint Dependency in E3**:
   E3 does not inspect or validate `index.tsv.checkpoint`. The checkpoint is an internal state mechanism for E2.

### Worked Example: Records 101, 105, 106

Suppose `sample.log` contains:
```text
101	1700000001	ERROR	driver	disk write timeout failure
105	1700000005	INFO	auth	user admin login success
106	1700000006	ERROR	auth	user admin login failure
```

Relevant Postings (Illustrative Subset):
```text
admin	105
admin	106
disk	101
driver	101
error	101
error	106
failure	101
failure	106
login	105
login	106
success	105
timeout	101
user	105
user	106
write	101
```

Query: `term = "failure"`, `severity = "ERROR"`
1. `idx.find("failure")` returns $\{101, 106\}$.
2. E3 scans `sample.log`:
   - Line 1 (ID 101): In $\{101, 106\}$. Severity is `"ERROR"` (matches). Included.
   - Line 2 (ID 105): Not in $\{101, 106\}$. Skipped.
   - Line 3 (ID 106): In $\{101, 106\}$. Severity is `"ERROR"` (matches). Included.
3. Result: Records 101 and 106 returned.

### Integration Contract Requirements

| Interface / Asset | Contract Requirement | Reason |
| :--- | :--- | :--- |
| `InvertedIndex` Type | Must remain `std::map<std::string, std::set<unsigned long long>>` | Required by `load_index()` and `search_logs()` |
| Index TSV Format | Must remain `<term>\t<record_id>\n` | Parsed by `load_index()` |
| Query Normalization | Single token passed to `Query::term`; normalized via `lower()` | `lower()` does not split words; multi-word strings fail exact key match |
| Record Storage | Inverted index stores **IDs only**, not full records | Keeps index compact and decoupled from log schema |

---

## 5. Checkpoint Design and Format

The checkpoint file records the exact synchronization boundary between the log file and the inverted index.

### `CHECKPOINT_V2` File Format

The checkpoint file is stored at `<index_path>.checkpoint` (e.g., `data/index.tsv.checkpoint`). It uses a strict line-based key-value format:

```text
CHECKPOINT_V2
log_offset=16384
indexed_records=250
last_record_id=250
index_size=12450
index_checksum=13589204910294821033
log_fingerprint=9823401928301928472
```

### Field Definitions

1. `log_offset` ($\text{uint64}$):
   - The byte offset in the log file up to which all complete records have been indexed.
   - Must point to the byte immediately following a newline (`\n`).
2. `indexed_records` ($\text{uint64}$):
   - The cumulative count of records parsed and integrated into the index.
3. `last_record_id` ($\text{uint64}$):
   - The `LogRecord::id` of the last record parsed in the processed log segment. E2 updates `cp.last_record_id = r.id;` sequentially for each valid record encountered; it reflects the last parsed record rather than a mathematically computed maximum.
4. `index_size` ($\text{uint64}$):
   - The exact byte length of `index.tsv` on disk at the time of checkpoint creation.
5. `index_checksum` ($\text{uint64}$):
   - The 64-bit FNV-1a hash computed over the entire content of `index.tsv`.
6. `log_fingerprint` ($\text{uint64}$):
   - The 64-bit FNV-1a hash computed over the log file prefix from byte 0 up to `log_offset`.

### Separation of Checkpoint Parsing and Integrity Verification

The architecture separates checkpoint file parsing from filesystem integrity verification:

#### 1. Checkpoint Parsing (`load_checkpoint`)
`load_checkpoint()` strictly validates the syntax and internal structure of the `.checkpoint` file:
- **Magic Header Mismatch**: Rejects files not beginning with `"CHECKPOINT_V2"`. (Legacy `"CHECKPOINT_V1"` is explicitly rejected with an upgrade error requiring a rebuild).
- **Missing Delimiter**: Rejects lines lacking an `=` separator.
- **Malformed Numeric Values**: Rejects non-digit characters (`123abc`), negative values (`-50`), empty values (`log_offset=`), or overflow exceeding $\text{UINT64\_MAX}$ using `parse_uint64_strict()`.
- **Duplicate Keys**: Rejects checkpoints with repeated keys.
- **Missing Required Keys**: Ensures all 6 mandatory keys (`log_offset`, `indexed_records`, `last_record_id`, `index_size`, `index_checksum`, `log_fingerprint`) are present.
- If parsing fails, `load_checkpoint()` sets `cp = IndexCheckpoint{}` and returns `false`.

#### 2. Filesystem Integrity Verification (`update_index`)
`update_index()` uses the parsed checkpoint to verify physical disk consistency before proceeding with incremental updates:
- **Index File Existence**: Verifies that `index.tsv` exists.
- **Index Size Check**: Calls `get_file_size(index_path, actual_index_size)` and verifies `actual_index_size == cp.index_size`.
- **Index Content Checksum**: Calls `compute_index_checksum(index_path, actual_checksum, chk_err)` and verifies `actual_checksum == cp.index_checksum`.
- **Log Prefix Fingerprint**: Under the shared lock, calls `compute_log_fingerprint(log_path, cp.log_offset, actual_log_fp, fp_err)` and verifies `actual_log_fp == cp.log_fingerprint`.

#### 3. Full-Rebuild Fallback
If `load_checkpoint()` fails, or if any of the size, checksum, or log prefix fingerprint checks in `update_index()` fail, `update_index()` automatically abandons incremental processing and falls back to `build_index_locked()`. This safely reconstructs both `index.tsv` and `index.tsv.checkpoint` from scratch using the log file.

---

## 6. Algorithms and Complexity

```mermaid
flowchart TD
    Start([update_index Called]) --> LockIdx[Acquire Exclusive Index Lock]
    LockIdx --> CheckExists{Index & Checkpoint<br/>Exist?}
    CheckExists -- No --> FallbackRebuild[Fall back to build_index_locked]
    CheckExists -- Yes --> LoadCP[Load & Validate CHECKPOINT_V2 Structure]
    LoadCP -- Invalid --> FallbackRebuild
    LoadCP -- Valid --> ValidateIdx[Verify index_size & index_checksum]
    ValidateIdx -- Mismatch --> FallbackRebuild
    ValidateIdx -- Match --> RetryLoop[Enter Snapshot Retry Loop<br/>attempt = 0..4 (1 initial + 4 retries)]

    RetryLoop --> RestoreState[Restore cp = original_cp<br/>idx.clear]
    RestoreState --> SharedLock[Acquire Non-Blocking Shared Log Lock]
    SharedLock -- Lock Busy (attempts 0..3) --> Backoff[Sleep 5ms, 10ms, 20ms, 40ms] --> RetryLoop
    SharedLock -- Lock Busy (attempt 4) --> LockFail([Return false with lock error<br/>No sleep after 5th attempt; max 75ms])
    SharedLock -- Acquired --> CheckLogSize[Check log size >= cp.log_offset]
    CheckLogSize -- Size < cp.log_offset --> FallbackRebuild
    CheckLogSize -- OK --> ValidateLogFP[Verify log prefix fingerprint at cp.log_offset]
    ValidateLogFP -- Mismatch --> FallbackRebuild
    ValidateLogFP -- Match --> FindNL[Find last_nl_offset]
    FindNL --> CheckTrunc{last_nl_offset < cp.log_offset?}
    CheckTrunc -- Yes (Truncated) --> FallbackRebuild
    CheckTrunc -- No --> CheckNewData{last_nl_offset == cp.log_offset?}
    CheckNewData -- Yes (No-op) --> ReturnTrue([Return true: Nothing to Index])
    CheckNewData -- No --> ReadAppend[Seek to cp.log_offset<br/>Read new complete records<br/>Insert into idx]
    ReadAppend --> RecheckFP[Compute final_new_fp at last_nl_offset]
    RecheckFP --> FPMatch{final_new_fp == initial_new_fp?}
    FPMatch -- Mismatch (Log mutated) --> ReleaseLock[Release Shared Lock] --> MismatchBackoff[Sleep 5ms, 10ms, 20ms, 40ms, 80ms<br/>80ms after 5th attempt] --> RetryLoop
    FPMatch -- Match --> CommitStage[Hold Shared Lock<br/>Write index.tsv.tmp<br/>Flush & Replace index.tsv]
    CommitStage --> WriteCP[Write checkpoint.tmp<br/>Flush & Replace checkpoint]
    WriteCP --> Success([Release Locks & Return true])
    RetryLoop -. Retry exhausted after 5 attempts .-> FallbackRebuild
```

### 1. 64-Bit FNV-1a Hash Algorithm

The Fowler–Noll–Vo (FNV-1a) hash is an efficient, non-cryptographic hash providing good dispersion and low collision rates for integrity checks:

- **Offset Basis**: `14695981039346656037ULL` (`0xcbf29ce484222325`)
- **Prime**: `1099511628211ULL` (`0x100000001b3`)

$$\text{hash} \leftarrow \text{hash} \oplus \text{byte}$$
$$\text{hash} \leftarrow \text{hash} \times 1099511628211$$

#### Log Prefix Fingerprint Behavior
In `compute_log_fingerprint()`:
- **Offset Zero Case**: When `offset == 0`, the function checks that the log file exists and is accessible. Upon successful validation, it returns `out_fingerprint = 0` (deterministic zero). It does not compute a hash for an empty prefix.
- **Offset Non-Zero Case**: When `offset > 0`, the target byte `offset` is first hashed into the offset basis before reading file bytes:
  ```cpp
  std::uint64_t hash = FNV_OFFSET_BASIS_64;
  hash = fnv1a_update(hash, reinterpret_cast<const char*>(&offset), sizeof(offset));
  ```
  The file is then read in 64 KB chunks up to `offset`, updating the hash. This incorporates the boundary into the hash calculation.

### 2. Complete-Line Backward Scanning

To avoid reading entire multi-gigabyte log files simply to find the trailing boundary, `find_last_newline_offset()` inspects the last byte directly:
1. Seek to $\text{total} - 1$. If `last_ch == '\n'`, return $\text{total}$ in $\mathcal{O}(1)$.
2. If the last byte is not `\n`, scan backwards in 4096-byte chunks.
3. Return the byte offset immediately following the last newline (`start + i + 1`). If no newline is found, return 0.

### Complexity Analysis

| Operation | Time Complexity | Disk I/O Complexity | Space Complexity |
| :--- | :--- | :--- | :--- |
| Tokenization per Record | $\mathcal{O}(L)$ | $0$ (in-memory) | $\mathcal{O}(L)$ |
| Record Term Deduplication | $\mathcal{O}(M \log M)$ | $0$ (in-memory) | $\mathcal{O}(M)$ |
| Incremental Index Update (`update_index`) | $\mathcal{O}\left(B_{\text{prior}} + \Delta N \cdot L + (\text{Postings}_{\text{total}}) \log |\Sigma| + P_{\text{total}}\right)$ | Read $\mathcal{O}(B_{\text{prior}} + \Delta B + P_{\text{existing}} + P_{\text{total}})$, Write $\mathcal{O}(P_{\text{total}})$ | $\mathcal{O}(\text{Postings}_{\text{total}})$ |
| Full Index Rebuild (`build_index`) | $\mathcal{O}\left(B + N \cdot L \log |\Sigma| + P_{\text{total}}\right)$ | Read $\mathcal{O}(B + P_{\text{total}})$, Write $\mathcal{O}(P_{\text{total}})$ | $\mathcal{O}(\text{Postings}_{\text{total}})$ |
| Index Checksum Computation | $\mathcal{O}(\text{IndexSize})$ | $\mathcal{O}(\text{IndexSize})$ read in 64 KB chunks | $\mathcal{O}(1)$ |
| Query Lookup & Search (E3) | $\mathcal{O}(P_{\text{total}} \log |\Sigma|)$ load + $\mathcal{O}(\log |\Sigma|)$ lookup + $\mathcal{O}(N_{\text{log lines}} \cdot \log K)$ scan | Read $\mathcal{O}(P_{\text{total}} + B)$ | $\mathcal{O}(\text{Postings}_{\text{total}}) + \mathcal{O}(R_{\text{matching}})$ |

*Notation: $L$ = record length, $M$ = tokens per record, $N$ = total records, $\Delta N$ = newly appended records, $B$ = total log bytes, $\Delta B$ = newly appended log bytes, $B_{\text{prior}}$ = log prefix bytes up to checkpoint, $P_{\text{existing}}$ = existing index bytes, $P_{\text{total}}$ = total index bytes, $|\Sigma|$ = unique vocabulary terms, $K$ = candidate IDs, $R_{\text{matching}}$ = returned records.*

#### Incremental Indexing Cost Breakdown
While log scanning and record parsing are restricted strictly to newly appended log records ($\mathcal{O}(\Delta N)$), **the total cost of an incremental update is not bounded by $\Delta N$ alone**. Because the inverted index is stored as a contiguous TSV file, `update_index()` must:
1. Verify the existing index size and FNV-1a checksum ($\mathcal{O}(P_{\text{existing}})$ read).
2. Verify the prior log prefix fingerprint ($\mathcal{O}(B_{\text{prior}})$ read).
3. Load the existing index into memory ($\mathcal{O}(P_{\text{existing}})$ read, $\mathcal{O}(\text{Postings}_{\text{existing}} \log |\Sigma|)$ insertion).
4. Parse newly appended log records ($\mathcal{O}(\Delta B)$ read, $\mathcal{O}(\Delta N \cdot L)$ tokenization).
5. Insert new postings into the in-memory map ($\mathcal{O}(\Delta \text{Postings} \log |\Sigma|)$).
6. Rewrite the entire combined index to disk ($\mathcal{O}(P_{\text{total}})$ write).
7. Compute the checksum of the newly written index ($\mathcal{O}(P_{\text{total}})$ read).

Thus, overall update time scales with both the increment ($\Delta N$) and the total size of the existing index ($P_{\text{total}}$).

#### E3 Search Memory Architecture
In `search_logs()`, E3 invokes `load_index()`, loading every posting into an in-memory `InvertedIndex` map. Consequently, query memory usage is not bounded by candidate IDs ($\mathcal{O}(K)$), but is dominated by holding the complete index in memory ($\mathcal{O}(\text{Postings}_{\text{total}})$), alongside the materialized vector of matching `LogRecord` instances ($\mathcal{O}(R_{\text{matching}} \cdot L_{\text{record}})$).

---

## 7. Incremental Indexing Step-by-Step

The `update_index()` procedure executes in strict sequential order:

1. **Acquire Index Lock**:
   Instantiates `IndexLockGuard lock(index_path, error)`. Locks `index.tsv.lock` exclusively across all processes and threads.
2. **Pre-flight Existence Check**:
   If either `index_path` or `checkpoint_path` is missing, immediately branches to `build_index_locked()`.
3. **Load and Validate Checkpoint Structure**:
   Calls `load_checkpoint()`. If the file is malformed, uses legacy V1, or has invalid keys, branches to `build_index_locked()`.
4. **Validate Index File Integrity**:
   - Compares physical size of `index.tsv` against `cp.index_size`.
   - Computes FNV-1a checksum of `index.tsv` via `compute_index_checksum()` and compares with `cp.index_checksum`.
   - If either fails, branches to `build_index_locked()`.
5. **Preserve Checkpoint State**:
   Saves `const IndexCheckpoint original_cp = cp;` prior to entering the retry loop.
6. **Enter Snapshot Retry Loop** (Max 5 total attempts: 1 initial attempt + 4 subsequent retries, `attempt = 0..4`):
   - **Reset State**: Sets `cp = original_cp;` and calls `idx.clear();`.
   - **Acquire Shared Log Lock**: Instantiates `LogSharedLockGuard`. If locked by an E1 exclusive append:
     - On attempts 0, 1, 2, 3: releases failed lock guard, sleeps for `backoff_ms` (5 ms, 10 ms, 20 ms, 40 ms), doubles `backoff_ms`, and retries.
     - On attempt 4 (the fifth attempt / fourth retry): no sleep occurs; returns `false` immediately with error `"failed to acquire shared lock on log file after retries: " + log_path`. Total backoff delay on lock contention is $5 + 10 + 20 + 40 = 75\text{ ms}$.
   - **Verify Log File Size**: Under shared lock, ensures log size $\ge cp.\text{log\_offset}$.
   - **Verify Prior Prefix Fingerprint**: Under shared lock, computes FNV-1a hash from byte 0 to $cp.\text{log\_offset}$. If mismatched, branches to `build_index_locked()`.
   - **Find Current Boundary**: Calls `find_last_newline_offset(log_path, last_nl_offset)`.
   - **Check Truncation**: If `last_nl_offset < cp.log_offset`, log was truncated; branches to `build_index_locked()`.
   - **Check No-Op**: If `last_nl_offset == cp.log_offset`, returns `true` immediately (clean no-op, nothing new to index).
   - **Compute Initial Target Fingerprint**: Computes FNV-1a hash of log up to `last_nl_offset`.
   - **Load Baseline Postings**: Calls `load_index(index_path, idx, error)`.
   - **Parse New Records**: Seeks log to `cp.log_offset`. Reads line by line up to `last_nl_offset`. For each valid record, tokenizes, deduplicates, inserts postings into `idx`, increments `cp.indexed_records`, and sets `cp.last_record_id = r.id`.
   - **Re-verify Target Fingerprint**: Computes final FNV-1a hash up to `last_nl_offset`.
   - **Evaluate Snapshot Consistency**: If final hash $==$ initial hash, transfers ownership of `log_lock` to `held_log_lock` to **keep the shared lock held continuously** during disk persistence, and breaks out of the loop.
   - If mismatched (concurrent write changed the prefix): releases lock, sleeps backoff delay (5 ms, 10 ms, 20 ms, 40 ms, 80 ms), and retries. The 80 ms sleep occurs after the fifth attempt without producing a sixth attempt; once retries are exhausted, `update_index()` falls back to `build_index_locked()` for a full rebuild (unlike `build_index_locked()`, which returns a snapshot-consistency failure error).
7. **Commit Index File**:
   Writes `idx` to `index_path + ".tmp"` in 64 KB chunks, flushes buffers (`FlushFileBuffers` / `fsync`), closes handle, and atomically replaces `index.tsv`.
8. **Verify Committed Index Size & Checksum**:
   Calculates `cp.index_size` and `cp.index_checksum` from the newly committed `index.tsv`.
9. **Commit Checkpoint**:
   Updates `cp.log_fingerprint = final_new_fp` and `cp.valid = true`. Writes `CHECKPOINT_V2` to `cp_path + ".tmp"`, flushes, and atomically replaces `index.tsv.checkpoint`.
10. **Release Locks**:
    `held_log_lock` and `IndexLockGuard` go out of scope, releasing shared log access and exclusive index access.

---

## 8. Locking, Concurrency, and Crash Recovery

### Two-Phase Independent File Replacement

A critical architectural reality of E2 is that the index file and the checkpoint file are **two separate disk files**. Operating systems do not provide a primitive to atomically commit two separate files in one multi-file transaction.

```text
[Step 1: Write index.tmp] ---> [Step 2: Replace index.tsv]
                                          |
                              (CRASH WINDOW: Index updated, Checkpoint stale)
                                          v
[Step 3: Write checkpoint.tmp] -> [Step 4: Replace checkpoint]
```

### Crash Scenarios and Invariant Guarantees

1. **Crash during Step 1 (writing `index.tmp`)**:
   - The original `index.tsv` and `index.tsv.checkpoint` remain untouched.
   - Upon restart, the checkpoint matches `index.tsv`. No data loss.
2. **Crash between Step 2 and Step 4 (Index replaced, Checkpoint stale)**:
   - On disk: `index.tsv` contains new records, but `index.tsv.checkpoint` reflects the prior state.
   - Detection: During the next `update_index()` call:
     - `get_file_size(index_path, actual_size)` finds `actual_size != cp.index_size`, OR
     - `compute_index_checksum(index_path, actual_chk)` finds `actual_chk != cp.index_checksum`.
   - Recovery: E2 detects the mismatch and automatically falls back to `build_index_locked()`, cleanly reconstructing both files from the log file.
3. **Crash during E1 Log Append (Torn Log Record)**:
   - E1 crashed before writing a terminating newline `\n`.
   - E2's `find_last_newline_offset()` ignores the torn bytes and indexes only up to the last `\n`.
   - When E5 runs, `ls::recover()` truncates the torn bytes using `log_path + ".recover.tmp"` and triggers `build_index()`.

---

## 9. Comparison with Alternative Approaches

| Feature / Dimension | Current Implementation | Alternative Approach | Trade-offs & Rationale |
| :--- | :--- | :--- | :--- |
| **Search Structure** | Inverted Index (`std::map<string, set<id>>`) | Sequential Log Scanning (Grep) | Inverted index provides $\mathcal{O}(\log |\Sigma|)$ term lookup vs $\mathcal{O}(N)$ full file scan. Sequential scanning avoids index overhead but degrades rapidly on large logs with repeated queries. |
| **Index Updates** | Incremental Indexing (`update_index`) | Full Rebuild Every Batch (`build_index`) | Incremental indexing avoids re-reading and re-parsing earlier log lines, parsing only new log records ($\mathcal{O}(\Delta B_{\text{log}})$). However, the existing index must still be validated, loaded into memory, and completely rewritten with the new postings ($\mathcal{O}(P_{\text{total}})$). In contrast, a full rebuild re-parses the entire log ($\mathcal{O}(B_{\text{log}})$) from byte 0. |
| **Map Container** | Ordered Map (`std::map`, `std::set`) | Hash Map (`std::unordered_map`, `std::unordered_set`) | Ordered containers guarantee deterministic, byte-identical TSV serialization and reproducible checksums. Hash maps offer $\mathcal{O}(1)$ average lookup but undefined iteration order and hash-table rehash overhead. |
| **Integrity Hash** | FNV-1a 64-bit Non-Cryptographic Hash | SHA-256 Cryptographic Hash | FNV-1a processes data efficiently with zero external dependencies. SHA-256 provides cryptographic preimage resistance but incurs significant CPU overhead unnecessary for local corruption detection. |
| **Prefix Integrity** | Full-Prefix FNV-1a Hash (Offset Bound) | File Size / `mtime` Timestamp Check | File size and `mtime` fail to detect in-place byte mutations or same-size record replacements. Full-prefix hashing reliably catches middle modifications while bounding verification cost. |
| **Concurrency Model** | OS-Level File Locking (`LockFileEx` / `flock`) | Dedicated Single-Writer Daemon / IPC Server | File locking avoids background service management and network socket overhead. However, it requires OS-specific implementations and cooperative lock acquisition. |
| **Change Detection** | Named Event Signaling (Win32) + Periodic Polling | Pure Polling (Timer-only) | On Windows, named events allow E2 to wake up promptly upon record append without waiting for the full polling timeout. On POSIX, polling provides a fallback timer mechanism. |

---

## 10. How to Build and Run the Project

All commands should be executed from an **MSYS2 UCRT64** terminal.

### 1. Enter the Backend Directory
Start from the repository root (`Multiprocess-Log-Search-System`):

```bash
cd backend
```

### 2. Configure CMake
Generate the build system using the dedicated Phase 2.5 build directory:

```bash
cmake -S . -B build_phase25 -DCMAKE_BUILD_TYPE=Debug
```
*What this does*: Evaluates `CMakeLists.txt`, configures C++17 compiler flags (`-Wall -Wextra -Wpedantic`), and prepares build files inside `backend/build_phase25/`.

### 3. Compile the Targets
Compile both the main CLI application (`logsearch.exe`) and the test suite (`unit_tests.exe`) in parallel:

```bash
cmake --build build_phase25 --parallel
```
*What this does*: Compiles all `.cpp` files in `src/` and `tests/` into binaries located at:
- `backend/build_phase25/logsearch.exe`
- `backend/build_phase25/unit_tests.exe`

### 4. Run the Automated Test Suite
Execute the CTest runner:

```bash
ctest --test-dir build_phase25 --output-on-failure
```

For detailed, verbose test execution output showing each passing test case:

```bash
ctest --test-dir build_phase25 --output-on-failure -V
```

---

## 11. CLI Commands and Syntax

The CLI entrypoint is defined in `backend/src/main.cpp`. The following commands are supported:

### 1. `produce`
Generates synthetic log records for testing concurrent ingestion.
```bash
./build_phase25/logsearch.exe produce <log_path> <count> <producer_id>
```
- `<log_path>`: Target log file path (e.g., `data/logs.tsv`).
- `<count>`: Number of records to append.
- `<producer_id>`: Integer ID used to partition record IDs: $(\text{producer\_id} \times 10^8) + (i + 1)$ for zero-based $0 \le i < \text{count}$ (produces non-overlapping IDs assuming distinct non-negative producer IDs, $\text{count} \le 10^8$, and values within unsigned 64-bit limits).

### 2. `index`
Performs a **full index rebuild** from byte 0 of the log file.
```bash
./build_phase25/logsearch.exe index <log_path> <index_path>
```
> [!IMPORTANT]
> Clearly distinguish:
> - **CLI `index`**: Performs a **full index rebuild** through `ls::build_index()`. It does **not** perform incremental updates.
> - **C++ API `update_index()`**: Performs an **incremental index update** processing only newly appended complete records.
> - **E1 `append_record()`**: Performs safe locked record ingestion with flush to the log file.

### 3. `search`
Searches an index for matching records and prints results to `stdout`.
```bash
./build_phase25/logsearch.exe search <log_path> <index_path> <term>
```
- `<term>`: The word or token to search for. E3 folds `<term>` to lowercase, retrieves matching IDs from `<index_path>`, resolves records from `<log_path>`, and outputs matches followed by `count=<total>`.

### 4. `recover`
Sanitizes torn log boundaries and rebuilds the index.
```bash
./build_phase25/logsearch.exe recover <log_path> <index_path>
```
- Calls `ls::recover()`: truncates trailing non-newline-terminated bytes from `<log_path>` and reconstructs `<index_path>`.

### 5. `serve`
Launches the HTTP search microserver (POSIX systems only).
```bash
./build_phase25/logsearch.exe serve <log_path> <index_path> <port>
```

---

## 12. Guided End-to-End Walkthrough

Follow these instructions to verify E2 and E3 integration in an isolated manual test workspace.

### Step 1: Create an Isolated Test Directory
From `backend/`:
```bash
mkdir -p build_phase25/manual_e2
cd build_phase25/manual_e2
```

### Step 2: Create a Sample Log File
Create `sample.log` containing four valid TSV records:
```bash
cat << 'EOF' > sample.log
101	1700000001	ERROR	kernel	disk controller timeout failure
102	1700000002	WARN	network	network packet dropped on interface eth0
103	1700000003	INFO	auth	user admin login success
104	1700000004	ERROR	auth	user admin login failure bad password
EOF
```

Each row contains five tab-separated fields:
1. `id`: Positive 64-bit unsigned integer.
2. `timestamp`: Unix epoch timestamp.
3. `severity`: Logging level (`ERROR`, `WARN`, `INFO`).
4. `source`: Subsystem identifier (`kernel`, `network`, `auth`).
5. `message`: Descriptive log text.

### Step 3: Build the Baseline Index
Run the `logsearch.exe` binary:
```bash
../logsearch.exe index sample.log sample_index.tsv
```
Output:
```text
index built
```

Inspect the generated index and checkpoint files:
```bash
cat sample_index.tsv
```
```bash
cat sample_index.tsv.checkpoint
```
```bash
ls -l
```

### Step 4: Execute E3 Search Queries
```bash
../logsearch.exe search sample.log sample_index.tsv disk
```
*Expected*: Record 101 returned, `count=1`.

```bash
../logsearch.exe search sample.log sample_index.tsv error
```
*Expected*: Records 101 and 104 returned (matches `severity` field), `count=2`.

```bash
../logsearch.exe search sample.log sample_index.tsv admin
```
*Expected*: Records 103 and 104 returned, `count=2`.

```bash
../logsearch.exe search sample.log sample_index.tsv nonexistent
```
*Expected*: No records output, `count=0`.

---

### Step 5: Test Incremental Indexing via C++ Driver

Create a standalone test driver named `update_driver.cpp`:

```cpp
#include "logsearch/common.hpp"
#include "logsearch/e2_index.hpp"
#include <iostream>
#include <string>

int main() {
    const std::string log = "sample.log";
    const std::string idx = "sample_index.tsv";
    std::string err;

    std::cout << "Invoking ls::update_index()...\n";
    if (!ls::update_index(log, idx, err)) {
        std::cerr << "Incremental update failed: " << err << "\n";
        return 1;
    }
    std::cout << "Incremental update succeeded cleanly.\n";
    return 0;
}
```

Compile the driver with `g++` (linking `common.cpp` and `e2_index.cpp`):
```bash
g++ -std=c++17 -I../../include update_driver.cpp \
    ../../src/common.cpp ../../src/e2_index.cpp \
    -o update_driver.exe
```

Append a fifth record to `sample.log`:
```bash
printf "105\t1700000005\tWARN\tdatabase\tdatabase connection pool exhausted\n" >> sample.log
```

Run the incremental update driver:
```bash
./update_driver.exe
```

Verify that the new term is searchable:
```bash
../logsearch.exe search sample.log sample_index.tsv exhausted
```
*Expected*: Record 105 returned, `count=1`.

Inspect `sample_index.tsv.checkpoint`:
Verify that `indexed_records=5` and `last_record_id=105`.

---

### Step 6: Test Combined E1 + E2 Programmatic Ingestion

Create `e1_e2_pipeline.cpp`:

```cpp
#include "logsearch/common.hpp"
#include "logsearch/e1_ingestion.hpp"
#include "logsearch/e2_index.hpp"
#include <iostream>
#include <string>

int main() {
    const std::string log = "sample.log";
    const std::string idx = "sample_index.tsv";
    std::string err;

    // 1. E1 safely appends a record with exclusive file locking and disk flush
    ls::LogRecord r{
        106,
        1700000006,
        "CRITICAL",
        "storage",
        "nvme drive wear level critical threshold exceeded"
    };

    std::cout << "E1: Appending record 106...\n";
    if (!ls::append_record(log, r, err)) {
        std::cerr << "E1 append failed: " << err << "\n";
        return 1;
    }

    // 2. E2 performs incremental update under shared log lock
    std::cout << "E2: Running incremental index update...\n";
    if (!ls::update_index(log, idx, err)) {
        std::cerr << "E2 update failed: " << err << "\n";
        return 1;
    }

    std::cout << "Pipeline completed successfully.\n";
    return 0;
}
```

Compile and execute:
```bash
g++ -std=c++17 -I../../include e1_e2_pipeline.cpp \
    ../../src/common.cpp ../../src/e1_ingestion.cpp ../../src/e2_index.cpp \
    -o e1_e2_pipeline.exe
```
```bash
./e1_e2_pipeline.exe
```

Verify with E3:
```bash
../logsearch.exe search sample.log sample_index.tsv nvme
```
*Expected*: Record 106 returned.

---

## 13. Manual Recovery and Integrity Scenarios

Execute these tests inside `backend/build_phase25/manual_e2/` to observe E2's crash recovery and data protection mechanisms.

### Scenario 1: Repeated Update with No New Data (No-Op)
- **Goal**: Confirm that invoking `update_index()` when no new records have been added does not modify files or duplicate postings.
- **Action**:
  ```bash
  sha256sum sample_index.tsv sample_index.tsv.checkpoint > before.sha256
  ./update_driver.exe
  sha256sum --check before.sha256
  ```
- **Expected Outcome**: Files match their hashes exactly. Zero changes to index or checkpoint.

### Scenario 2: Incomplete Trailing Line (Torn Write)
- **Goal**: Verify that partial writes without a trailing `\n` are ignored until completed.
- **Action**:
  ```bash
  # Append incomplete fragment
  printf "107\t1700000007\tINFO\tworker\tincomplete task fragment" >> sample.log
  ./update_driver.exe
  ../logsearch.exe search sample.log sample_index.tsv fragment
  ```
  *Expected*: `count=0`. Fragment is ignored.
  ```bash
  # Complete the line
  printf " completed successfully\n" >> sample.log
  ./update_driver.exe
  ../logsearch.exe search sample.log sample_index.tsv fragment
  ```
  *Expected*: Record 107 returned, `count=1`.

### Scenario 3: Same-Size Index Corruption Detection
- **Goal**: Verify that in-place byte alteration in `index.tsv` without changing file size triggers an automatic full rebuild.
- **Action**:
  ```bash
  # Mutate a character inside sample_index.tsv
  python -c "
  with open('sample_index.tsv', 'r+b') as f:
      c = f.read(1)
      f.seek(0)
      f.write(b'z' if c != b'z' else b'a')
  "
  ./update_driver.exe
  ```
- **Verification**: Checkpoint `index_checksum` is updated, and corrupted postings are repaired. E3 queries return valid results.

### Scenario 4: Same-Size Middle Log Modification Detection
- **Goal**: Verify that tampering with an already indexed log record triggers full index reconstruction via prefix fingerprint verification.
- **Action**:
  ```bash
  python -c "
  with open('sample.log', 'rb') as f:
      content = f.read()
  # Replace all occurrences of 'admin' with 'root_' (exact same 5 bytes)
  mutated = content.replace(b'admin', b'root_')
  with open('sample.log', 'wb') as f:
      f.write(mutated)
  "
  ./update_driver.exe
  ../logsearch.exe search sample.log sample_index.tsv root_
  ../logsearch.exe search sample.log sample_index.tsv admin
  ```
- **Expected Outcome**: Fingerprint mismatch is detected on the log prefix. E2 falls back to `build_index_locked()`. `"root_"` is now found in records 103 and 104 (`count=2`), and `"admin"` postings are completely purged (`count=0`).

---

## 14. Automated Test Suite Summary

The automated unit test suite is defined in `backend/tests/unit_tests.cpp`. It covers all major operational requirements:

```bash
ctest --test-dir build_phase25 --output-on-failure
```

### Test Categories

1. **Serialization & Tokenization Tests** (`main`):
   - Validates tab-delimited parsing, character folding, underscore preservation, and malformed line rejection.
2. **E1 Concurrency and File Locking Stress Test** (`main`):
   - Spawns concurrent producer threads appending 100 records each using `append_record()`. Validates non-overlapping IDs across producer partitions (under the 100M per-producer precondition) and absence of interleaved writes.
3. **Phase 2.1 Strict Checkpoint Validation** (`test_e2_checkpoint_validation_strict`):
   - 9 negative tests: invalid magic header, `CHECKPOINT_V1` header rejection, non-numeric values (`123abc`), negative values, empty fields, overflow values, duplicate keys, missing keys, missing delimiters.
4. **Phase 2.1 Index Content and Log Integrity** (`test_e2_index_and_log_integrity`):
   - Same-size index corruption detection via FNV-1a checksum.
   - Whole-log replacement detection via log-prefix fingerprint.
   - Strict unsigned 64-bit integer parsing in `load_index()`.
5. **Phase 2.1 Multiprocess Concurrency** (`test_e2_multiprocess_concurrency`):
   - Competing updater threads synchronizing on `index.tsv.lock` while a background thread continuously appends to the log.
6. **Phase 2 Comprehensive Test Suite** (`test_e2_comprehensive`):
   - 18 test cases verifying empty logs, malformed lines, torn writes, restart recovery, missing checkpoint recovery, corrupt checkpoint recovery, and atomic replacement.
7. **Phase 2.3 Consistency Corrections** (`test_e2_phase23_corrections`):
   - Empty-prefix fingerprint validation (verifying non-existent file failure vs. empty file zero fingerprint).
   - Middle-modification regression test (600 records, $>8192$ bytes, mutating byte outside first and last 4096-byte windows).
   - Realistic crash recovery using process termination hook (`LOGSEARCH_CRASH_AFTER_INDEX_WRITE`) with exit code 42.
8. **Phase 2.5 Retry Accounting and Lock Contention** (`test_e2_phase25_corrections`):
   - Incremental snapshot retry accounting: verifies that failed snapshot retries restore checkpoint counters and do not duplicate postings.
   - Part A: Exclusive write lock held throughout retry window $\to$ returns clear error after 5 total attempts (1 initial attempt + 4 retries with delays of 5, 10, 20, 40 ms totaling 75 ms of sleep; no sleep occurs after the 5th attempt) without corrupting state.
   - Part B: Exclusive lock released during retry window (after 20 ms) $\to$ exercises retry progression across backoff intervals. When an exclusive lock is held for 20 ms:
     - Attempt 1 at approximately 0 ms: fails (lock busy).
     - Sleep 5 ms.
     - Attempt 2 at approximately 5 ms: fails (lock busy).
     - Sleep 10 ms.
     - Attempt 3 at approximately 15 ms: fails because the exclusive lock is still held (15 ms < 20 ms).
     - Sleep 20 ms.
     - Attempt 4 at approximately 35 ms: can acquire the shared lock, assuming no other writer holds it (35 ms > 20 ms), and completes update cleanly.
     *(Note: These are nominal approximate timings based on thread sleep intervals, not hard real-time guarantees, and are subject to OS thread scheduling jitter).*
   - Part C: Full rebuild failure under lock contention $\to$ fails safely without modifying existing index or checkpoint files.

---

## 15. Developer Guidelines and Best Practices

To maintain data integrity and compatibility across E1, E2, and E3, observe the following rules:

### Critical Rules

- [x] **Never modify tokenization in E2 without updating E3**: If `tokenize()` or `lower()` is changed in `common.cpp`, both index generation and query parsing must be recompiled together. Mismatches lead to silent search failures.
- [x] **Never bypass `IndexLockGuard`**: All index modifications (full rebuild or incremental) must acquire the exclusive index lock. Multiple processes updating the index concurrently without this lock will corrupt the staging and temporary files.
- [x] **Do not treat notifications as the source of truth**: The Win32 Named Event is an advisory wake-up signal on Windows (and stubbed on POSIX). Always rely on `cp.log_offset` and `last_nl_offset` on disk to determine what data needs indexing.
- [x] **Never index beyond the last complete newline**: Always use `find_last_newline_offset()`. Reading partial lines at EOF introduces corrupt tokens and breaks byte offset accounting.
- [x] **Remember that the CLI `index` command is a full rebuild**: `logsearch index log idx` calls `build_index()`. Use the C++ API (`update_index`) for incremental operations.
- [x] **Do not treat FNV-1a as cryptographic security**: FNV-1a is designed for high-speed local data integrity verification (detecting accidental disk corruption, torn writes, or power losses). It does not protect against adversarial cryptographic attacks.
- [x] **Do not modify tracked datasets during manual testing**: Always run manual experiments in isolated temporary directories (such as `backend/build_phase25/manual_e2/`).

### Integration Checklist for E3 Developers

Before connecting new E3 search features:
- [ ] Ensure query term normalization uses `ls::lower(query.term)`.
- [ ] Confirm query terms passed to `Query::term` are single tokens without whitespace or punctuation delimiters, as `search_logs()` uses `lower()` for case-folding and performs an exact token lookup against `InvertedIndex`.
- [ ] Confirm that `load_index()` is invoked once per query batch, not per record.
- [ ] Verify that E3 opens `log_path` in binary or standard read-only mode without requesting exclusive locks.
- [ ] When implementing multi-term boolean queries (`AND` / `OR`), intersect or union the candidate `std::set<unsigned long long>` ID sets **in memory** before opening the log file to fetch records.
