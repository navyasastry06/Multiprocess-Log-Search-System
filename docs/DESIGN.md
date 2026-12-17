> **Note:** This is a historical architecture baseline preserved for project context. For current Windows build instructions, live PostgreSQL/Supabase schema usage (`logs`, `source`, `index_term`, `record_term`), E4 HTTP security/API endpoints, and frontend setup, see the root [README.md](../README.md).

# DESIGN.md — Log Analytics System: Database and Architecture Design

**Project:** Log Analytics System  
**Team:** 01  
**Guide:** Dr. Sujata C  
**Database:** PostgreSQL  
**Status:** Proposed Implementation Baseline  
**Version:** 1.0

---

# 1. Introduction

## 1.1 Purpose

The Log Analytics System is designed to ingest, store, index, search, and recover log records collected from multiple datasets and runtime producers.

The system uses PostgreSQL for structured and persistent storage. C++ processing engines use a common TSV format for log processing, while E2 maintains a separate file-based inverted index for efficient keyword searching.

This design aims to provide:

- Reliable storage of structured log records.
- Support for multiple log sources.
- Concurrent log ingestion.
- Efficient keyword-based searching.
- Filtering based on severity, source, and timestamp.
- Recovery from incomplete file writes and index failures.
- Clear separation of responsibilities between engines.

## 1.2 Design Approach

The system follows a hybrid database and file-based processing approach.

1. PostgreSQL stores the original structured log records.
2. A normalized relational schema separates source information from individual log records.
3. A derived TSV file provides a common interface for the C++ engines.
4. E2 maintains a separate inverted index file.
5. E3 processes search queries and applies filters.
6. E4 exposes the functionality through an HTTP API.
7. E5 handles recovery of derived files and the inverted index.

The inverted index is not stored in PostgreSQL. This avoids maintaining two independent copies of the same indexing information.

---

# 2. System Architecture

The system consists of five engines.

| Engine | Name | Responsibility |
|---|---|---|
| E1 | Ingestion and Persistence | Reads, validates, and stores log records. Handles concurrent producers and generates the processing file. |
| E2 | Indexing and Search | Tokenizes log records and maintains the inverted index. |
| E3 | Query Processing | Processes search requests and applies filters. |
| E4 | HTTP API | Accepts client requests and returns JSON responses. |
| E5 | Recovery | Repairs incomplete processing files and rebuilds the inverted index. |

## 2.1 Overall Architecture

```text
                  INPUT DATASETS
                        |
                        v
                +----------------+
                |      E1        |
                | Ingestion and  |
                | Persistence    |
                +----------------+
                        |
                        v
                +----------------+
                |   PostgreSQL   |
                |                |
                | SOURCE         |
                | LOG_RECORD     |
                +----------------+
                        |
                        v
                +----------------+
                |  Dataset /     |
                |  File Export   |
                +----------------+
                        |
                        v
                  logs.tsv
                        |
                        v
                +----------------+
                |      E2        |
                | Inverted Index |
                +----------------+
                        |
                        v
                +----------------+
                |      E3        |
                | Query Processing|
                +----------------+
                        |
                        v
                +----------------+
                |      E4        |
                |   HTTP API     |
                +----------------+
                        |
                        v
                    CLIENT

                +----------------+
                |      E5        |
                |   Recovery     |
                +----------------+
                   |          |
                   v          v
                logs.tsv   Index File
```

The diagram represents the logical flow. E5 can access the PostgreSQL records when regenerating derived processing files.

## 2.2 Initial Dataset Workflow

1. The original dataset is imported into PostgreSQL.
2. E1 validates and stores the records.
3. The dataset preparation process exports the records into the agreed five-field TSV format.
4. E2 reads the TSV file and builds the initial inverted index.
5. E4 receives search requests.
6. E3 processes the requests and obtains matching record IDs from E2.
7. Matching records are retrieved and filtered.
8. E4 returns the results in JSON format.

## 2.3 Concurrent Ingestion Workflow

1. Multiple producers generate or receive log records.
2. E1 validates each record.
3. E1 stores the structured record in PostgreSQL.
4. E1 appends the corresponding five-field record to the runtime TSV file.
5. E1 notifies E2 that new records are available.
6. E2 reads complete new records and updates the inverted index.
7. E3 and E4 can access the updated search results.
8. E5 handles recovery if an incomplete write or index inconsistency occurs.

---

# 3. Dataset Specification

## 3.1 Dataset Composition

The initial dataset contains 30,000 log records collected from 15 source datasets.

| Source dataset | Approximate records |
|---|---:|
| Android | 2,000 |
| Apache | 2,000 |
| BGL | 2,000 |
| Hadoop | 2,000 |
| HDFS | 2,000 |
| HealthApp | 2,000 |
| HPC | 2,000 |
| Linux | 2,000 |
| Mac | 2,000 |
| OpenSSH | 2,000 |
| OpenStack | 2,000 |
| Proxifier | 2,000 |
| Thunderbird | 2,000 |
| Windows | 2,000 |
| Zookeeper | 2,000 |
| **Total** | **30,000** |

## 3.2 Dataset Statistics

| Attribute | Count |
|---|---:|
| Total records | 30,000 |
| Complete timestamps | 20,000 |
| Missing/incomplete timestamps | 10,000 |
| Recognized severity values | 16,000 |
| Records without recognized severity | 14,000 |

These values are used to validate the initial import.

## 3.3 Dataset Files

The dataset package contains:

- `combined_logs_30000.csv` — Combined source records.
- `schema.sql` — PostgreSQL table definitions.
- `database.sql` — Database initialization script.
- `prepare_logs.py` — Dataset preparation and TSV generation.
- `README_dataset.md` — Dataset documentation.
- `tools/import_csv.py` — CSV import utility.
- `data/logs_full.tsv` — Initial processing file.

---

# 4. Database Design

## 4.1 Database Selection

PostgreSQL is selected as the relational database management system.

It provides:

- Primary key and foreign key constraints.
- Transaction support.
- Support for structured and semi-structured data.
- JSONB storage.
- Indexing for frequently queried attributes.
- Reliable persistent storage.

PostgreSQL acts as the authoritative storage for the structured log records.

The TSV file and inverted index are derived processing files and can be regenerated from the database.

## 4.2 Relational Schema

The database contains two tables:

1. `SOURCE`
2. `LOG_RECORD`

The `SOURCE` table stores information about the datasets from which logs originate.

The `LOG_RECORD` table stores the actual log records and references the corresponding source using a foreign key.

### 4.2.1 SOURCE Table

The SOURCE table stores unique source dataset information.

| Attribute | Data type | Constraint | Description |
|---|---|---|---|
| `source_id` | INTEGER | Primary Key, Identity | Unique identifier for a source |
| `source_name` | VARCHAR(40) | UNIQUE, NOT NULL | Name of the source dataset |

Examples of source names include Android, Apache, Hadoop, Linux, Windows, and Zookeeper.

Each source is stored only once in the SOURCE table.

### 4.2.2 LOG_RECORD Table

The LOG_RECORD table stores individual log records.

| Attribute | Data type | Constraint | Description |
|---|---|---|---|
| `record_id` | VARCHAR(80) | Primary Key | Original record identifier |
| `engine_record_id` | BIGINT | UNIQUE, NOT NULL | Numeric ID used by the processing engines |
| `source_id` | INTEGER | Foreign Key, NOT NULL | References SOURCE |
| `source_line_id` | BIGINT | NOT NULL | Original line ID within the source |
| `event_timestamp` | TIMESTAMPTZ(6) | NULL allowed | Event timestamp stored in UTC |
| `timestamp_is_complete` | BOOLEAN | NOT NULL | Indicates timestamp completeness |
| `severity_raw` | VARCHAR(40) | NULL allowed | Original severity value |
| `severity_category` | VARCHAR(20) | NULL allowed | Normalized severity |
| `component` | VARCHAR(255) | NULL allowed | Component generating the log |
| `content` | TEXT | NULL allowed | Main log message |
| `event_id` | VARCHAR(100) | NULL allowed | Source-provided event identifier |
| `event_template` | TEXT | NULL allowed | Event template |
| `raw_record` | JSONB | NULL allowed | Original structured record |

### 4.2.3 Primary and Foreign Keys

- `SOURCE.source_id` is the primary key of SOURCE.
- `LOG_RECORD.record_id` is the primary key of LOG_RECORD.
- `LOG_RECORD.engine_record_id` is unique and identifies records in the processing files.
- `LOG_RECORD.source_id` references `SOURCE.source_id`.

The original record identifier uses the format:

```text
SourceDataset:LineId
```

For example:

```text
Android:125
Apache:205
```

The `event_id` is not globally unique and is not used as a primary key.

### 4.2.4 Why SOURCE Is a Separate Table

Multiple log records can originate from the same source dataset.

Instead of storing the complete source dataset name repeatedly in every database row, the SOURCE table stores each source once.

The LOG_RECORD table references it using `source_id`.

This reduces repeated source information and establishes a clear one-to-many relationship.

## 4.3 PostgreSQL Schema

The following SQL defines the relational schema.

```sql
CREATE TABLE SOURCE (
    source_id INTEGER GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    source_name VARCHAR(40) UNIQUE NOT NULL
);

CREATE TABLE LOG_RECORD (
    record_id VARCHAR(80) PRIMARY KEY,
    engine_record_id BIGINT UNIQUE NOT NULL,

    source_id INTEGER NOT NULL,

    source_line_id BIGINT NOT NULL,
    event_timestamp TIMESTAMPTZ(6),
    timestamp_is_complete BOOLEAN NOT NULL,

    severity_raw VARCHAR(40),
    severity_category VARCHAR(20),

    component VARCHAR(255),
    content TEXT,

    event_id VARCHAR(100),
    event_template TEXT,
    raw_record JSONB,

    CONSTRAINT fk_log_source
        FOREIGN KEY (source_id)
        REFERENCES SOURCE(source_id)
);
```

Additional indexes can be created for commonly filtered attributes.

```sql
CREATE INDEX idx_log_timestamp
ON LOG_RECORD(event_timestamp);

CREATE INDEX idx_log_severity
ON LOG_RECORD(severity_category);

CREATE INDEX idx_log_source
ON LOG_RECORD(source_id);
```

The primary key and unique constraints already create indexes for their respective columns.

## 4.4 Database Relationships

The database contains one primary relationship:

**SOURCE to LOG_RECORD**

- Cardinality: One-to-Many (1:N).
- One source can generate multiple log records.
- Each log record belongs to one source.

The relationship is implemented using `source_id` as a foreign key in LOG_RECORD.

---

# 5. Common Data Interface: TSV

## 5.1 Purpose

The C++ engines use a common TSV file format to exchange log records.

This separates database storage from the processing and indexing implementation.

The initial dataset is exported to:

`data/logs_full.tsv`

The runtime ingestion file is:

`data/logs.tsv`

## 5.2 Record Format

Each log record contains exactly five fields:

```text
<id>\t<timestamp>\t<severity>\t<source>\t<message>\n
```

| Field | Format | Description |
|---|---|---|
| ID | uint64 | Numeric engine record ID |
| Timestamp | int64 | Unix epoch seconds in UTC |
| Severity | String | Normalized severity |
| Source | String | `source_dataset/component` |
| Message | String | Log content |

Example:

```text
1    1700000000    INFO    Android/ActivityManager    Application started
```

The actual fields are separated by tab characters.

## 5.3 Field Rules

### ID

- Initial dataset IDs are assigned using row positions from 1 to 30,000.
- IDs remain stable as long as the original dataset ordering remains unchanged.
- The numeric ID is stored in `engine_record_id`.
- It is different from the original string `record_id`.

For runtime producers, IDs are generated using:

```text
id = producer_id * 100000000 + sequence_number
```

Each producer receives a dedicated ID range.

### Timestamp

- Stored as Unix epoch seconds.
- Uses UTC.
- Missing or incomplete timestamps are represented as `0`.
- Timestamp `0` indicates that a valid timestamp is unavailable.

### Severity

- Uses the normalized severity category.
- Missing or unrecognized severity becomes `UNKNOWN`.
- `WARNING` is normalized to `WARN`.
- Severity filtering is case-insensitive.

### Source

The source field is generated by combining:

```text
source_dataset/component
```

The source dataset name is obtained through the SOURCE table relationship.

### Message

- Contains the log content.
- Tab characters are replaced with spaces.
- Newline and carriage-return characters are replaced with spaces.
- Each log record must occupy one physical line.

## 5.4 TSV Integrity Rules

1. Every complete record contains exactly five fields.
2. Fields are separated by tab characters.
3. No field contains tabs, newline characters, or carriage returns.
4. Missing values use the defined representations.
5. Every complete record ends with a newline.
6. A missing final newline indicates a potentially incomplete final record.
7. Record IDs must be unique.

---

# 6. Database-to-TSV Mapping

The dataset preparation process converts the structured PostgreSQL records into the five-field TSV format.

| PostgreSQL attribute | TSV field | Transformation |
|---|---|---|
| `engine_record_id` | ID | Used directly |
| `event_timestamp` | Timestamp | Converted to UTC Unix epoch seconds; missing becomes 0 |
| `severity_category` | Severity | Missing becomes UNKNOWN |
| `SOURCE.source_name` + `component` | Source | Combined using `/` |
| `content` | Message | Tabs and line breaks replaced with spaces |

The remaining structured attributes stay in PostgreSQL.

This is intentional. The database stores the complete log record, while the TSV contains only the fields required by the current search implementation.

Any change to the TSV format must be discussed and agreed upon by the engine owners.

---

# 7. Engine Responsibilities

## 7.1 E1 — Ingestion and Persistence Engine

**Responsibility:** Read, validate, and persist log records.

E1 handles both initial dataset ingestion and concurrent runtime ingestion.

### Initial Dataset Ingestion

1. Read records from the combined dataset.
2. Validate the available attributes.
3. Identify the source dataset.
4. Insert the source into SOURCE if it does not already exist.
5. Retrieve its `source_id`.
6. Insert the corresponding log record into LOG_RECORD.
7. Assign a stable numeric `engine_record_id`.
8. Generate the initial TSV file.

Source insertion and log insertion must be performed in a PostgreSQL transaction so that a log record is not committed with an invalid source reference.

### Concurrent Runtime Ingestion

1. Receive records from multiple producers.
2. Validate the incoming records.
3. Generate unique engine record IDs.
4. Identify or insert the corresponding source.
5. Store the structured record in PostgreSQL.
6. Append the corresponding five-field record to `logs.tsv`.
7. Flush the file according to the agreed persistence requirement.
8. Notify E2 that new records are available.

### PostgreSQL Persistence

- Use PostgreSQL transactions for database insertion.
- Enforce primary key and foreign key constraints.
- Reject duplicate record IDs.
- Do not report a record as successfully persisted if its database transaction fails.

### File Persistence

- Concurrent producers must not interleave record contents.
- The complete record append operation must be synchronized.
- Every complete record must end with a newline.
- The implementation must handle write and flush failures.

### Windows Implementation

The Windows implementation must use:

- `LockFileEx` to acquire the required file lock.
- `UnlockFileEx` to release the lock.
- The appropriate Windows file-flush operation to provide the agreed persistence guarantee.

The lock must cover the complete record append operation.

### Database and File Consistency

PostgreSQL is the authoritative storage.

The runtime ingestion order is:

1. Commit the log record to PostgreSQL.
2. Append the corresponding record to the TSV file.
3. Complete the required flush operation.
4. Notify E2.

If the TSV append fails after the PostgreSQL transaction succeeds, the record remains safely stored in PostgreSQL. The derived TSV file must be reconciled or regenerated before indexing continues.

The same engine record ID must be retained during regeneration.

**Output:**
- PostgreSQL SOURCE and LOG_RECORD tables.
- `data/logs_full.tsv` for initial processing.
- `data/logs.tsv` for runtime processing.
- IPC notification to E2.

## 7.2 E2 — Indexing and Search Engine

**Responsibility:** Build and maintain the inverted index.

E2 reads complete records from the TSV file and extracts searchable tokens.

### Tokenization Rules

- Convert tokens to lowercase.
- Alphanumeric characters and underscores are considered valid token characters.
- Extract tokens from:

```text
message + " " + severity + " " + source
```

### Inverted Index Format

Each posting is stored as one line:

```text
<term>\t<record_id>\n
```

A term can have multiple record IDs.

### Index Construction

1. Read complete records from the TSV file.
2. Extract tokens using the agreed tokenization rules.
3. Associate each token with its record ID.
4. Store term-record associations in the inverted index.
5. Remove duplicate term-record pairs.
6. Write the resulting index to the index file.

The logical representation is:

```text
database    1
connection  1
failed      1
database    2
```

### Index Update

- E2 must support incremental indexing.
- Only newly appended complete records should be processed.
- Already indexed records must not be indexed repeatedly.
- Record IDs identify individual records.

### Atomic Index Replacement

When rebuilding the index:

1. Write the new index to a temporary file.
2. Complete and flush the temporary file.
3. Replace the previous index atomically.

Use:
- `MoveFileExA` on Windows.
- `rename` on POSIX systems.

If rebuilding fails before replacement, the previous valid index should remain available.

### Important Design Decision

The inverted index is maintained as a separate file.

The database does not contain `INDEX_TERM` or `RECORD_TERM` tables in this implementation.

This avoids duplicate index maintenance and keeps E2 independent of database-based token storage.

## 7.3 E3 — Query Processing Engine

**Responsibility:** Process search requests and apply filters.

Supported search operations include:

- Keyword search.
- Severity filtering.
- Source filtering.
- Timestamp range filtering.
- Combination of supported filters.

### Search Flow

1. Receive the query from E4.
2. Validate the query and filters.
3. Request matching record IDs from E2.
4. Retrieve the corresponding records.
5. Apply the requested filters.
6. Return matching records to E4.

### Severity Filtering

- Comparison is case-insensitive.
- `WARNING` is normalized to `WARN`.
- Missing severity is represented as `UNKNOWN` in the processing file.

### Timestamp Filtering

- Only records with valid timestamps (`timestamp > 0`) participate in time-range matching.
- Range boundaries are inclusive.
- Timestamp `0` records are included when no lower timestamp boundary excludes them.
- If `from_ts > 0`, timestamp `0` records are excluded.

### Source Filtering

The source field uses the agreed format:

```text
source_dataset/component
```

Source filtering must follow the same representation and comparison rules across the engines.

## 7.4 E4 — HTTP API Engine

**Responsibility:** Expose the search functionality through an HTTP interface.

E4 communicates with E3 and returns results to clients.

### Responsibilities

- Accept HTTP requests.
- Validate request parameters.
- Forward queries to E3.
- Receive search results.
- Convert results into JSON.
- Return appropriate HTTP status codes.

E4 must not independently implement database ingestion, tokenization, or inverted-index maintenance.

### Platform Compatibility

The existing POSIX socket implementation is not compatible with native Windows.

The implementation must either:

- Use Winsock2 for Windows compatibility, or
- Use an explicitly agreed WSL execution environment.

## 7.5 E5 — Recovery Engine

**Responsibility:** Restore consistency between PostgreSQL, the TSV processing file, and the inverted index.

PostgreSQL remains the authoritative source. The TSV and index are derived files.

### Recovery Procedure

1. Coordinate with E1 and prevent uncontrolled writes during recovery.
2. Inspect the runtime TSV file.
3. Check whether the final byte is a newline.
4. If the final record is incomplete, locate the last complete newline.
5. Truncate the incomplete final record.
6. Reconcile the TSV with PostgreSQL.
7. If required, regenerate the TSV from committed database records using their existing `engine_record_id` values.
8. Rebuild the inverted index from the repaired or regenerated TSV.
9. Write the new index to a temporary file.
10. Atomically replace the previous index.
11. Resume normal ingestion and indexing.

### Recovery Rules

- PostgreSQL records are not deleted merely because a TSV append failed.
- Incomplete final TSV records are discarded from the derived file.
- Complete database records must be retained.
- The TSV must be reconciled with the database before indexing resumes.
- The index must represent the repaired TSV.
- A failed index rebuild must not replace the previous valid index.

### Current Limitations

- Arbitrary mid-file corruption is outside the initial recovery scope.
- Concurrent recovery operations are outside the initial scope.
- Recovery must coordinate with active producers before modifying shared files.

---

# 8. Concurrency and Runtime Ingestion

## 8.1 Multiple Producers

The runtime system supports multiple producer processes generating log records.

Each producer receives a unique producer ID and maintains its own sequence number.

The resulting engine record IDs must not collide.

## 8.2 File Synchronization

Concurrent producers append records to a shared TSV file.

The Windows implementation uses `LockFileEx` and `UnlockFileEx` to coordinate access.

The lock must protect the entire record append operation so that bytes from different producers cannot interleave.

## 8.3 Persistence Guarantee

The system distinguishes between:

- A successful database transaction.
- A successful file write.
- A successful file flush.

A record is not considered fully available to E2 until its corresponding TSV record is complete and the required flush succeeds.

If the file operation fails after the database transaction commits, the record must be reconciled from PostgreSQL.

## 8.4 IPC Notification

After successful file persistence, E1 notifies E2 that new records are available.

The IPC mechanism must allow E2 to receive notifications without continuous busy-waiting.

**Decision pending:** The team must finalize the IPC mechanism.

Possible options:

- Windows Named Pipes.
- UNIX domain sockets.
- Shared memory with synchronization.

The selected mechanism and notification message format must be documented before implementation.

## 8.5 Log Tailing

E2 must detect newly appended records and update the inverted index incrementally.

Possible mechanisms:

- Windows: `ReadDirectoryChangesW` or another agreed file-monitoring mechanism.
- Linux: `inotify`.
- Alternative: periodic polling.

The selected mechanism must:
- Detect newly available data.
- Process only complete records.
- Avoid indexing records multiple times.
- Handle missed notifications through file reconciliation or periodic checking.

---

# 9. Error Handling

| Situation | Expected behaviour |
|---|---|
| Missing timestamp | Store as NULL in PostgreSQL and 0 in TSV |
| Missing severity | Preserve the original value if available; use UNKNOWN in TSV |
| Unrecognized severity | Normalize to UNKNOWN for processing |
| Missing source | Reject the record or report a validation error |
| Duplicate record ID | Reject the duplicate |
| Duplicate log message | Preserve as a separate record |
| Foreign key violation | Reject the database transaction |
| File-lock failure | Report failure and retry according to the agreed policy |
| Database insertion failure | Do not append or notify E2 |
| TSV append failure | Retain the committed database record and reconcile the TSV |
| Missing final newline | E5 removes the incomplete final record and reconciles |
| Index rebuild failure | Retain the previous valid index |
| IPC notification failure | Report the failure and ensure new records can be detected later |

---

# 10. File and Directory Structure

The proposed logical repository structure is:

```text
log-analytics/
│
├── data/
│   ├── combined_logs_30000.csv
│   ├── logs_full.tsv
│   └── logs.tsv
│
├── database/
│   ├── schema.sql
│   └── database.sql
│
├── tools/
│   ├── import_csv.py
│   └── prepare_logs.py
│
├── E1/
│   └── e1_ingestion.cpp
│
├── E2/
│   └── e2_indexing.cpp
│
├── E3/
│   └── e3_query.cpp
│
├── E4/
│   └── e4_api.cpp
│
├── E5/
│   └── e5_recovery.cpp
│
├── index/
│   └── inverted_index.txt
│
├── README.md
└── DESIGN.md
```

Actual folder and file names can be adjusted to match the repository.

---

# 11. Interface Contracts

The following contracts must remain consistent across all engines.

| Producer | Consumer | Interface | Contract |
|---|---|---|---|
| Dataset import | PostgreSQL | SQL insertion | Valid SOURCE and LOG_RECORD records |
| PostgreSQL | Dataset preparation | Database read | Structured log records |
| Dataset preparation | E2 | TSV file | Five fields per complete record |
| E1 | PostgreSQL | SQL transaction | Structured persistent record |
| E1 | Runtime TSV | File append | Complete newline-terminated record |
| E1 | E2 | IPC notification | Indicates newly available records |
| E2 | E3 | Search interface | Returns matching record IDs |
| E3 | E2 | Index lookup | Receives candidate record IDs |
| E3 | E4 | Query result | Returns filtered records |
| E4 | Client | HTTP / JSON | Returns search results |
| E5 | PostgreSQL | Database read | Reconciles derived records |
| E5 | Runtime TSV | File repair | Removes incomplete final record |
| E5 | E2 index | Index rebuild | Reconstructs the index from repaired data |

Changes to shared interfaces must be discussed and documented before implementation.

---

# 12. Acceptance Criteria

## 12.1 Database

- [ ] PostgreSQL database is created successfully.
- [ ] SOURCE contains the unique source dataset names.
- [ ] LOG_RECORD contains the structured log records.
- [ ] Primary key and foreign key constraints work correctly.
- [ ] Duplicate record IDs are rejected.
- [ ] All 30,000 initial records are imported.
- [ ] The expected dataset statistics are verified.
- [ ] Timestamp values are stored consistently in UTC.

## 12.2 TSV Generation

- [ ] The initial TSV contains 30,000 complete records.
- [ ] Every record contains exactly five fields.
- [ ] Numeric engine IDs are unique and stable.
- [ ] Missing timestamps are represented by 0.
- [ ] Missing severity is represented by UNKNOWN.
- [ ] Source is formatted as `source_dataset/component`.
- [ ] Messages containing tabs or line breaks do not break the TSV format.

## 12.3 Concurrent Ingestion

- [ ] Multiple producers can append records.
- [ ] Concurrent writes do not interleave record contents.
- [ ] Producer-generated IDs do not collide.
- [ ] Complete records end with newline characters.
- [ ] File-lock failures are handled.
- [ ] Database insertion failures are handled.
- [ ] File flush operations follow the agreed persistence guarantee.
- [ ] E2 receives notifications after successful file persistence.
- [ ] Database and TSV inconsistencies can be reconciled.

## 12.4 Indexing and Searching

- [ ] E2 builds an inverted index from the initial TSV.
- [ ] Tokenization follows the agreed rules.
- [ ] Duplicate messages remain separate records.
- [ ] New records can be indexed incrementally.
- [ ] Already indexed records are not indexed again.
- [ ] Index replacement is atomic.
- [ ] Keyword search returns the correct record IDs.
- [ ] Severity, source, and timestamp filters work correctly.

## 12.5 Recovery

- [ ] E5 detects an incomplete final TSV record.
- [ ] E5 removes the incomplete final record.
- [ ] Complete PostgreSQL records are retained.
- [ ] The TSV can be reconciled with PostgreSQL.
- [ ] The inverted index can be rebuilt.
- [ ] A failed index rebuild does not replace the previous valid index.

## 12.6 API and Integration

- [ ] E4 accepts valid HTTP search requests.
- [ ] E3 returns correctly filtered results.
- [ ] E4 returns valid JSON.
- [ ] All engines follow the shared interface contracts.
- [ ] The selected IPC and platform mechanisms work during integration.

---

# 13. Decisions Pending Confirmation

The following decisions are not considered finalized.

| ID | Decision | Responsibility | Status |
|---|---|---|---|
| D1 | Select IPC mechanism between E1 and E2 | Team / Gaurav | Pending |
| D2 | Finalize Windows file-locking implementation | E1 — Navya | Pending |
| D3 | Finalize Windows file-flush guarantee | E1 — Navya | Pending |
| D4 | Finalize Windows-compatible HTTP implementation or WSL environment | E4 — Gaurav | Pending |
| D5 | Finalize IPC notification message format | E1 and E2 | Pending |
| D6 | Select log tailing mechanism | E1 — Navya, with E2 coordination | Pending |
| D7 | Finalize recovery coordination with active producers | E1 and E5 | Pending |
| D8 | Finalize the exact database-to-TSV reconciliation procedure | E1 and E5 | Pending |

Once a decision is finalized, this document must be updated with the selected mechanism and its behaviour.

---

# 14. Design Constraints and Scope

The current implementation follows these constraints:

1. PostgreSQL is the authoritative persistent database.
2. The database contains SOURCE and LOG_RECORD tables.
3. LOG_RECORD stores the structured log attributes.
4. The initial dataset contains 30,000 records.
5. The C++ engines use the agreed five-field TSV interface.
6. E2 maintains a separate file-based inverted index.
7. INDEX_TERM and RECORD_TERM are not PostgreSQL tables in the current implementation.
8. Duplicate log messages must be preserved as separate records.
9. Concurrent ingestion must preserve complete record boundaries.
10. The TSV and index are derived files and can be regenerated from PostgreSQL.
11. E5 handles incomplete final records and index rebuilding.
12. Arbitrary mid-file corruption and concurrent recovery are outside the initial scope.
13. IPC and log-tailing mechanisms must be agreed upon before final implementation.
14. Changes to shared interfaces require team agreement and an update to this document.

---

# 15. Final Design Summary

The system uses a normalized PostgreSQL database for persistent structured log storage and a separate file-based inverted index for keyword searching.

The SOURCE table avoids repeated source dataset information, while LOG_RECORD stores the individual log records and references their source.

E1 handles ingestion and persistence, E2 manages the inverted index, E3 processes queries, E4 provides the HTTP interface, and E5 restores consistency between the database and derived processing files.

This design keeps database management, concurrent ingestion, indexing, query processing, and recovery as separate responsibilities while maintaining clearly defined interfaces between them.

**Document ownership:** All engine owners are responsible for keeping their implementations consistent with the shared interfaces and decisions defined in this document.