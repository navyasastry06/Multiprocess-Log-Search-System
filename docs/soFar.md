> **Note:** This is a historical project progress log and early PRD preserved for context. For the current repository structure, build commands (`backend/`), CLI usage, HTTP APIs, frontend setup, and test suites, see the root [README.md](../README.md).

# 1. Project Progress So Far

**Project:** Multiprocess Search Engine with Persistent Index

This section records the work completed so far and the features that are still planned or need verification.

## A. Repository and Development Setup

### 1. GitHub Repository

We used the existing team repository instead of creating a new one.

**Repository:** [Multiprocess-Log-Search-System](https://github.com/navyasastry06/Multiprocess-Log-Search-System)

The repository contains the original dataset and SQL-related files, which we intend to preserve.

Files include:

- `combined_logs_30000.csv` — combined log dataset containing records from 15 source datasets.
- `database.sql` — existing SQL schema/data.
- `schema.sql` — existing SQL schema.
- `README_dataset.md` — dataset documentation.
- `prepare_logs.py` — dataset preparation script.

The original SQL files are retained as dataset assets. The implementation database is planned to use PostgreSQL.

### 2. Windows Development Environment

The following development tools were set up and verified:

| Tool | Status |
|---|---|
| VS Code | In use |
| MSYS2 UCRT64 | Set up |
| GCC / G++ 16.2.0 | Available |
| CMake 4.4.4 | Available |
| Ninja 1.13.2 | Available |
| Git | Available |

Ninja was selected as the CMake build generator because the available `make` installation was built for Cygwin.

### 3. Starter C++ Project

A C++17 starter implementation was added to the existing repository.

Main project structure:

```text
include/logsearch/
src/
    common.cpp
    e1_ingestion.cpp
    e2_index.cpp
    e3_query.cpp
    e4_http.cpp
    e5_recovery.cpp
    main.cpp
tests/
    unit_tests.cpp
CMakeLists.txt
README.md
```

This is the starter foundation, not the completed system. Multiprocess communication, PostgreSQL integration, live log tailing, incremental indexing, HTTP functionality and comprehensive recovery still need implementation or verification.

## B. Compilation and Testing

### 1. Successful Build

The following commands were executed:

```bash
cmake -G Ninja -S . -B build
cmake --build build -j2
```

CMake configuration and compilation completed successfully.

### 2. Windows-Specific Recovery Test Fix

Initially, the unit test failed at:

```cpp
Assertion failed: recover(log,idx,error)
```

The likely cause was that `std::rename()` could not replace an existing file on Windows.

The implementation in `src/e2_index.cpp` and `src/e5_recovery.cpp` was updated to use Windows-specific file replacement through `MoveFileExA`, with replace-existing and write-through flags. The recovery code was also adjusted to close the input file before replacing it.

After the changes, the existing test suite passed:

```text
1/1 Test #1: unit_tests ... Passed
100% tests passed, 0 tests failed
```

This verifies the existing basic unit test, not every possible recovery scenario.

### 3. Program Launch

The executable was launched using:

```bash
./build/logsearch.exe
```

It displayed the command interface:

```text
Commands: produce <log> <count> <producer-id> |
index <log> <index> |
search <log> <index> <term> |
recover <log> <index> |
serve <log> <index> <port>
```

This confirms that the executable launches and displays its command interface.

The complete five-engine workflow has not yet been tested end to end. The 30,000-record dataset has also not yet been processed as part of the testing steps recorded here.

## C. Current Status

**Completed**

- Existing GitHub repository and development environment setup.
- C++17 starter project structure.
- Successful CMake configuration and compilation.
- Windows file-replacement fix for recovery.
- Existing basic unit test passes.
- Executable launches and displays its command interface.
- **E1 Win32 Native File Locking:** Implemented `LockFileEx` (with `LOCKFILE_EXCLUSIVE_LOCK`), `UnlockFileEx`, `SetFilePointerEx`, and durable disk flushing via `FlushFileBuffers` in `src/e1_ingestion.cpp`.
- **E1 Concurrent Ingestion & Multi-Producer Synchronization:** Tested and verified concurrent appends under extreme loads up to **50 independent concurrent processes writing 1,000 records each (50,000 records total)**, guaranteeing zero torn/interleaved writes, 100% record integrity, and unique deterministic record IDs (`producer_id * 100000000 + seq`).
- **E1 Inter-Process Communication (IPC):** Implemented Win32 Named Event signaling (`CreateEventA`, `SetEvent`, `WaitForSingleObject`) to notify downstream E2 indexer when new records are flushed.
- **E1 Automated Concurrency Unit Tests & Interactive Demo:** Added multi-threaded stress tests to `tests/unit_tests.cpp` (verifying 100% test pass rate) and provided an interactive benchmark utility (`demo_e1_concurrency.bat` / `demo_e1_concurrency.ps1`) for configurable multi-producer demonstrations.

**Still to implement or verify**

- PostgreSQL database integration (E1 persistence hook / E3 integration).
- Live log tailing in E2.
- Incremental inverted-index updates.
- Severity and timestamp filtering in E3.
- Complete HTTP query service in E4 (Winsock2 migration).
- Recovery and database-to-file reconciliation in E5.
- Full integration, performance and fault-injection testing.

---

# 2. Project PRD — Product Requirements Document

## 1. Project Details

- **Project Title:** Multiprocess Search Engine with Persistent Index
- **Team:** Team 01
- **Guide:** Dr. Sujata C
- **Project Date Recorded:** 3 October 2026
- **Programming Language:** C++17
- **Persistent Database:** PostgreSQL

## 2. Problem Statement

Log files can grow continuously as applications and systems generate records. Searching large log files by scanning every record can become inefficient, while concurrent producers and process failures introduce challenges related to data integrity and consistency.

The project aims to develop a multiprocess log-processing and search system that can ingest logs from multiple producers, persist records, maintain a persistent inverted index, retrieve relevant results efficiently, provide an HTTP query interface and recover a usable state after supported failures.

The project demonstrates concepts from:

- Operating Systems and Systems Programming
- Data Structures and Algorithms
- Database Management Systems
- Computer Networks

## 3. Team Members and Engine Assignments

| Team Member | SRN | Engine |
|---|---|---|
| Gaurav P Mukkannavar | 01FE24BCS007 | E4 — Network Query Service |
| Navya Sastry THM | 01FE24BCS065 | E1 — Concurrent Log Processing & Persistence |
| Anish S Naik | 01FE24BCS079 | E3 — Indexed Query Retrieval |
| K Sree Vaishnavi | 01FE24BCS082 | E2 — Persistent Inverted Indexing |

**E5 — Fault Recovery & Consistency** is a shared responsibility across the team, coordinated by Gaurav.

## 4. System Architecture

The system is organized into five cooperating engines.

### Overall Data Flow

1. Multiple log producer processes generate records.
2. E1 receives the records, persists them in PostgreSQL and maintains the shared TSV interface.
3. E1 notifies E2 when new records become available.
4. E2 reads new records from the TSV file, tokenizes them and updates the persistent inverted-index file.
5. E3 uses the inverted index to retrieve matching records and apply filters.
6. E4 exposes E3's query functionality through an HTTP API.
7. E5 validates and recovers persisted data and the derived index when supported failures occur.

### Main Components

| Component | Purpose |
|---|---|
| Log Producers | Generate records concurrently |
| E1 — Ingestion & Persistence | Receive, persist and coordinate log records |
| PostgreSQL | Store structured log records and source information |
| TSV Interface | Transfer newly persisted records to the indexing engine |
| E2 — Persistent Inverted Index | Build and maintain term-to-record mappings |
| Inverted-Index File | Persist searchable term-to-record mappings |
| E3 — Query Retrieval | Search indexed records and apply filters |
| E4 — HTTP Query Service | Accept client requests and return structured responses |
| E5 — Fault Recovery | Validate, reconcile and recover persisted data and indexes |

The PostgreSQL database is the authoritative structured storage. The TSV file and inverted-index file are derived data artifacts that can be regenerated or reconciled.

## 5. Engine Responsibilities

### E1 — Concurrent Log Processing & Persistence Engine

**Owner:** Navya Sastry THM  
**Subject Area:** Operating Systems and Systems Programming

Responsibilities:

- Support multiple independent log producer processes.
- Ingest newly generated log records.
- Persist structured log records in PostgreSQL.
- Maintain the shared `logs.tsv` file used by the indexing engine.
- Continuously detect newly appended records through log tailing.
- Coordinate communication between producers and downstream processes using IPC.
- Implement safe concurrent writes and file locking.
- Help prevent lost or inconsistent records during concurrent ingestion.

### E2 — Persistent Inverted Indexing Engine

**Owner:** K Sree Vaishnavi  
**Subject Area:** Data Structures and Algorithms

Responsibilities:

- Read records from the TSV interface.
- Tokenize log messages and relevant fields.
- Build and maintain an inverted index mapping terms to record IDs.
- Use suitable data structures, such as hash maps and posting lists.
- Persist the index in a separate file.
- Support incremental updates and safe rebuilding.
- Verify that indexed terms map to the correct records.

### E3 — Indexed Query Retrieval Engine

**Owner:** Anish S Naik  
**Subject Area:** DBMS and Data Structures and Algorithms

Responsibilities:

- Retrieve matching records using the inverted index.
- Support searches by term, severity and time range.
- Define and test query semantics and filter combinations.
- Collect expected results for a labelled evaluation dataset.
- Measure precision, recall, query latency and throughput.

### E4 — Network Query Service Engine

**Owner:** Gaurav P Mukkannavar  
**Subject Area:** Computer Networks

Responsibilities:

- Expose an HTTP API for search requests.
- Receive search terms and filter parameters.
- Validate client requests.
- Call E3 to retrieve matching records.
- Return structured results and appropriate error responses.

### E5 — Fault Recovery & Consistency Engine

**Owner:** Shared team responsibility; coordinated by Gaurav.

Responsibilities:

- Handle supported partial or corrupted writes.
- Recover a usable state after relevant process or write failures.
- Validate persisted PostgreSQL and TSV data.
- Reconcile PostgreSQL records with the TSV file when required.
- Rebuild or reconcile the derived inverted index.
- Check consistency between stored logs and the index.
- Test failure scenarios across engine boundaries.

## 6. Database and Storage Design

The system separates conceptual database design from physical implementation.

### 6.1 Conceptual Database Design (ER Diagram)

The conceptual ER diagram represents the logical data model using six entities:

1. **LOG** — represents individual log records.
2. **SOURCE** — represents the datasets or sources that generate log records.
3. **EVENT** — represents event-related information, including event IDs and templates.
4. **SEVERITY** — represents raw and normalized severity information.
5. **INDEX_TERM** — represents searchable terms.
6. **RECORD_TERM** — represents the relationship between log records and indexed terms.

The diagram illustrates the logical relationships between log records, their sources, event information, severity and searchable terms.

This is the conceptual representation of the system. It does not require every conceptual entity to be implemented as a separate PostgreSQL table.

### 6.2 Physical Database and Implementation Design

The actual implementation uses PostgreSQL with two relational tables.

**Table 1: SOURCE**

| Attribute | Data Type | Constraint |
|---|---|---|
| source_id | INTEGER | Primary Key, Identity |
| source_name | VARCHAR(40) | UNIQUE, NOT NULL |

This table stores the available log sources.

**Table 2: LOG_RECORD**

| Attribute | Data Type | Constraint |
|---|---|---|
| record_id | VARCHAR(80) | Primary Key |
| engine_record_id | BIGINT | UNIQUE, NOT NULL |
| source_id | INTEGER | Foreign Key, NOT NULL |
| source_line_id | BIGINT | NOT NULL |
| event_timestamp | TIMESTAMPTZ(6) | Nullable |
| timestamp_is_complete | BOOLEAN | NOT NULL |
| severity_raw | VARCHAR(40) | Nullable |
| severity_category | VARCHAR(20) | Nullable |
| component | VARCHAR(255) | Nullable |
| content | TEXT | Nullable |
| event_id | VARCHAR(100) | Nullable |
| event_template | TEXT | Nullable |
| raw_record | JSONB | Nullable |

The `source_id` attribute references the `SOURCE` table.

Additional indexes can be created on `event_timestamp`, `severity_category` and `source_id` to support database-side lookups where needed.

### 6.3 Mapping Between Conceptual and Physical Design

| Conceptual Entity | Physical Implementation |
|---|---|
| LOG | `LOG_RECORD` table |
| SOURCE | `SOURCE` table |
| EVENT | Attributes stored in `LOG_RECORD` |
| SEVERITY | Attributes stored in `LOG_RECORD` |
| INDEX_TERM | Separate inverted-index file |
| RECORD_TERM | Term-to-record postings in the inverted-index file |

This keeps the logical ER representation detailed while keeping the actual implementation simpler.

### 6.4 TSV Interface

The TSV file acts as the interface between E1 and E2.

**Runtime file:** `data/logs.tsv`  
**Initial dataset file:** `data/logs_full.tsv`

Each line contains exactly five tab-separated fields:

```text
<id>    <timestamp>    <severity>    <source>    <message>
```

| Field | Description |
|---|---|
| id | Numeric record ID (`engine_record_id`) |
| timestamp | UTC Unix epoch seconds; 0 if missing |
| severity | Normalized severity; `UNKNOWN` if missing or unrecognized |
| source | Source dataset and component |
| message | Log content |

Each complete record ends with a newline. Tabs and newline characters inside fields are replaced with spaces to preserve the five-field format.

The numeric `engine_record_id` provides a stable ID for the C++ engines, while `record_id` remains the primary key in PostgreSQL.

### 6.5 Inverted-Index File

E2 maintains the inverted index separately from PostgreSQL.

Each posting is stored as:

```text
<term>    <record_id>
```

The term is mapped to the corresponding numeric record ID from the TSV file.

The index supports incremental updates and can be rebuilt from the persisted log data when required.

**Important:** `INDEX_TERM` and `RECORD_TERM` are represented in the conceptual ER diagram, but are not separate PostgreSQL tables in the current physical implementation.

## 7. Functional Requirements

| ID | Requirement | Priority | Assigned Engine |
|---|---|---|---|
| FR-01 | Support multiple independent log producer processes concurrently. | Mandatory | E1 |
| FR-02 | Continuously ingest new records, including newly appended records through log tailing. | Mandatory | E1 |
| FR-03 | Persist structured log records in PostgreSQL. | Mandatory | E1 |
| FR-04 | Maintain an inverted index for ingested logs. | Mandatory | E2 |
| FR-05 | Support IPC among producer, indexer and query-server processes. | Mandatory | E1 / Cross-cutting |
| FR-06 | Handle supported partial or corrupted writes and recover a usable indexing state. | Mandatory | E5 |
| FR-07 | Provide an HTTP API for log-search and filter requests. | Mandatory | E4 |
| FR-08 | Search by term, severity and time range. | Mandatory | E3 |
| FR-09 | Reliably synchronize concurrent producers and the indexer without lost or inconsistent updates. | Challenge | E1 / E2 |
| FR-10 | Collect query-result data to evaluate precision and recall. | Challenge | E3 |

## 8. Dataset and Data Handling

The existing repository contains:

- `combined_logs_30000.csv`
- `database.sql`
- `schema.sql`
- `README_dataset.md`
- `prepare_logs.py`

The combined CSV includes records from 15 source datasets:

1. Android
2. Apache
3. BGL
4. Hadoop
5. HDFS
6. HealthApp
7. HPC
8. Linux
9. Mac
10. OpenSSH
11. OpenStack
12. Proxifier
13. Thunderbird
14. Windows
15. Zookeeper

Dataset characteristics:

- 30,000 total records.
- 20,000 records with complete timestamps.
- 10,000 records with missing or incomplete timestamps.
- 16,000 records with recognized severity.
- 14,000 records without recognized severity.

Data-handling requirements:

- Preserve source attribution wherever available.
- Inspect CSV headers and formats before implementing the importer.
- Handle missing fields and malformed records consistently.
- Normalize severity and timestamps consistently.
- Keep the original dataset unchanged.
- Use stable record IDs to maintain consistency between PostgreSQL and TSV.
- Define labelled expected results for precision and recall evaluation.
- Avoid deduplicating records solely because their messages are identical.

## 9. Query Requirements and Design Decisions

The implementation must support term, severity and time-range filtering.

The team must document the following query decisions:

- Whether multiple search terms use AND or OR semantics.
- Whether matching is case-insensitive.
- How punctuation and structured log fields are tokenized.
- How missing or unrecognized severity values are handled.
- Timestamp format, timezone and time-range boundaries.
- Result ordering and pagination, if required.
- HTTP error behavior for invalid parameters.
- How record IDs and duplicate records are handled.

Current indexing decisions:

- Convert tokens to lowercase.
- Treat alphanumeric characters and underscores as token characters.
- Build tokens from message, severity and source.
- Use `UNKNOWN` for missing or unrecognized severity.
- Use inclusive timestamp boundaries.
- Treat timestamp 0 as missing for time-filtering purposes.

## 10. Nonfunctional Requirements

These are acceptance targets, not results already achieved.

| ID | Requirement | Target |
|---|---|---|
| NFR-01 | Query latency | Search results within 2 seconds per query |
| NFR-02 | Indexing throughput | At least 1,000 records/second continuously for 60 seconds |
| NFR-03 | Benchmark repeatability | Run each benchmark 5 times; report average, minimum and maximum latency |
| NFR-04 | Concurrent ingestion | 5 concurrent producers with combined throughput of at least 1,000 records/second |
| NFR-05 | Search quality | Precision and recall each at least 90% on a defined labelled dataset |
| NFR-06 | Availability | At least 99% during a controlled 2-hour test |
| NFR-07 | Record integrity | 0% record loss across 100,000 records from 5 concurrent producers |

## 11. Ingestion, Synchronization and Recovery Design

### 11.1 E1 Ingestion Flow

The planned E1 processing sequence is:

1. Receive a log record from a producer.
2. Validate and prepare the record.
3. Insert the structured record into PostgreSQL.
4. Append the corresponding five-field record to `logs.tsv`.
5. Flush the file data according to the agreed persistence requirements.
6. Notify E2 that new records are available.

Concurrent producers must use appropriate synchronization and file locking to prevent interleaved or corrupted TSV writes.

### 11.2 Database and TSV Consistency

PostgreSQL and the TSV file are separate storage systems. A PostgreSQL transaction and a file append cannot be treated as one atomic operation.

The planned approach is:

- Commit the record to PostgreSQL.
- Append the corresponding record to the TSV file.
- If the TSV append fails after the database commit, retain the PostgreSQL record.
- Reconcile the TSV file using the same stable `engine_record_id`.
- Ensure that E2 does not index the same record more than once.

The exact reconciliation and retry procedure must be implemented and tested.

### 11.3 E5 Recovery

The recovery engine will:

- Identify an incomplete final TSV record.
- Truncate the file after the last complete newline when necessary.
- Reconcile missing TSV records against PostgreSQL.
- Rebuild the inverted index from valid records.
- Replace the rebuilt index atomically.

The current agreed recovery scope focuses on incomplete final records and index rebuilding. Mid-file corruption and simultaneous recovery processes require separate design decisions if they are to be supported.

## 12. Testing and Acceptance Plan

| Test Area | What to Verify |
|---|---|
| Record parsing | Valid records parse and serialize correctly; malformed records are handled safely |
| PostgreSQL storage | Records are inserted correctly and source foreign keys are valid |
| TSV generation | Five-field format, stable IDs and complete newline-terminated records |
| Index correctness | Known terms map to expected record IDs |
| Query correctness | Search and filters return expected records |
| Concurrent ingestion | Five producers' generated and persisted records are reconciled |
| IPC | Communication, errors, retries and shutdown behave correctly |
| HTTP | Valid requests, invalid parameters, empty results and errors are handled |
| Recovery | Incomplete records, corrupted indexes and simulated failures are tested |
| Performance | Five benchmark repetitions, latency summaries and throughput |
| Search quality | Precision and recall on labelled queries |
| Availability and integrity | Two-hour controlled test and 100,000 records across five producers |

Measured results and test conditions must be recorded rather than reporting targets as achieved without evidence.

## 13. Six-Week Implementation Plan

### Week 1 — Setup and Shared Interfaces

- Set up builds, Git workflow and tests.
- Agree on log-record, query and result formats.
- Finalize PostgreSQL schema and TSV format.
- Demonstrate a minimal end-to-end example.

### Week 2 — E1 Ingestion and Persistence

- Integrate PostgreSQL with E1.
- Implement concurrent producers and safe appends.
- Implement Windows file locking and persistence flushing.
- Add live log tailing and IPC.
- Test record counts and integrity.

### Week 3 — E2 Persistent Indexing

- Implement tokenization and posting lists.
- Build and persist the inverted index.
- Add reload and incremental update behavior.
- Validate term-to-record mappings.

### Week 4 — E3 Query and Evaluation

- Implement term, severity and time filters.
- Define query semantics.
- Build labelled test data and benchmarks.
- Measure query correctness and performance.

### Week 5 — E4 HTTP and Shared E5 Recovery

- Complete request validation and structured responses.
- Implement database-to-TSV reconciliation.
- Inject partial-write and process failures.
- Verify recovery and consistency.

### Week 6 — Integration and Acceptance

- Run functional and nonfunctional tests.
- Test 100,000 records from five concurrent producers.
- Run five benchmark repetitions.
- Evaluate precision and recall.
- Prepare the demonstration, report and limitations.

## 14. Deliverables

- C++17 source code and build instructions.
- PostgreSQL schema and database integration.
- Working ingestion, indexing, query, HTTP and recovery components.
- TSV interface and persistent inverted-index file.
- Automated tests and reproducible benchmark procedures.
- Dataset preparation notes and labelled evaluation data.
- Measured performance and search-quality results.
- Documentation covering architecture, interfaces, recovery guarantees and limitations.

## 15. Definition of Done

The project is complete when all mandatory functional requirements are implemented and tested, challenge requirements are addressed and measured, and any unmet targets are documented.

A successful build and passing basic unit tests are a good start, but they do not by themselves prove that the complete project requirements are satisfied.