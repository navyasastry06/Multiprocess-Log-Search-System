# 1. Project Progress So Far

Project: Multiprocess Search Engine with Persistent Index

I'll separate what we've actually done from what is still planned, so you can keep this as your project notes.

## A. Repository and development setup

### 1. GitHub repository

We used your existing repository rather than creating a new one.

Repository: [Multiprocess-Log-Search-System](https://github.com/navyasastry06/Multiprocess-Log-Search-System.git?utm_source=chatgpt.com)

The repository contains your team's dataset and SQL files, which we intended to preserve.

Files include:

- `combined_logs_30000.csv` — combined log dataset containing records from 15 source datasets.
- `database.sql` — SQL schema/data.
- `schema.sql` — SQL schema.
- `README_dataset.md` — dataset documentation.
- `prepare_logs.py` — dataset preparation script.

### 2. Windows development environment

We set up and verified the development tools on your Windows computer.

| Tool             | Status    |
| ---------------- | --------- |
| VS Code          | In use    |
| MSYS2 UCRT64     | Set up    |
| GCC / G++ 16.2.0 | Available |
| CMake 4.4.4      | Available |
| Ninja 1.13.2     | Available |
| Git              | Available |

We chose Ninja as the CMake build generator because your available `make` installation was built for Cygwin.

### 3. Starter C++ project

We added a C++17 starter implementation to the existing repository, including these main files:

```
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

This is a starter foundation, not the completed project. Some of the required multiprocess, networking, tailing and recovery features still need implementation or thorough testing.

## B. Compilation and testing

### 1. Successfully built the project

We ran:

```
cmake -G Ninja -S . -B build
cmake --build build -j2
```

CMake configuration and compilation succeeded.

### 2. Fixed a Windows-specific recovery test failure

Initially, the unit test failed at:

```
Assertion failed: recover(log,idx,error)
```

The likely cause was that `std::rename()` could not replace an existing file on Windows.

We updated `src/e2_index.cpp` and `src/e5_recovery.cpp` to use Windows-specific file replacement with `MoveFileExA`, including the replace-existing and write-through flags. The recovery code was also adjusted to close the input file before replacing it.

After these changes, the test suite passed:

```
1/1 Test #1: unit_tests ... Passed
100% tests passed, 0 tests failed
```

This verifies the existing basic unit test, not every possible recovery scenario.

### 3. Confirmed the program launches

We ran:

```
./build/logsearch.exe
```

It displayed:

```
Commands: produce <log> <count> <producer-id> | index <log> <index> | search <log> <index> <term> | recover <log> <index> | serve <log> <index> <port>
```

That confirms the executable launches and displays its command interface.

We have not yet run the complete sample workflow or verified all five engines end to end. You also have not started processing the 30,000-record dataset as part of the testing steps discussed here.

## C. Current status at a glance

Completed

Repository and environment setup, starter project compilation, Windows file-replacement fix, basic unit tests, executable launch.

Still to implement or verify

Concurrent producers, IPC, live log tailing, incremental indexing, severity/time filters, robust HTTP service, broader fault recovery, evaluation and performance testing.

# 2. Project PRD — Product Requirements Document

## 1. Project details

- Project title: Multiprocess Search Engine with Persistent Index
- Team: Team 01
- Guide: Dr. Sujata C
- Project date recorded: 3 October 2026
- Programming language: C++17

## 2. Problem statement

Log files can grow continuously as applications and systems produce records. Searching large logs by scanning every record can become inefficient, while concurrent producers and process failures introduce challenges around data integrity and consistency.

The project aims to develop a multiprocess log-processing and search system that can ingest logs from multiple producers, persist records, maintain a persistent inverted index, retrieve relevant results efficiently, provide an HTTP query interface, and recover a usable state after supported failures.

The project demonstrates concepts from:

- Operating Systems and Systems Programming
- Data Structures and Algorithms
- Database Management Systems
- Computer Networks

## 3. Team members and engine assignments

| Team member          | SRN          | Engine                                       |
| -------------------- | ------------ | -------------------------------------------- |
| Gaurav P Mukkannavar | 01FE24BCS007 | E4 — Network Query Service                   |
| Navya Sastry THM     | 01FE24BCS065 | E1 — Concurrent Log Processing & Persistence |
| Anish S Naik         | 01FE24BCS079 | E3 — Indexed Query Retrieval                 |
| K Sree Vaishnavi     | 01FE24BCS082 | E2 — Persistent Inverted Indexing            |

E5 — Fault Recovery & Consistency is a shared responsibility across the team, coordinated by Gaurav.

## 4. System architecture

The system is organized into five cooperating engines.

Multiple Log Producers

Generate log records concurrently

E1 — Ingestion & Persistence

Append, persist and coordinate log records through IPC

E2 — Persistent Inverted Index

Tokenize records and maintain term-to-record mappings

E3 — Query Retrieval & Evaluation

Search records, apply filters and measure result quality

E4 — HTTP Query Service

Accept client requests and return structured responses

E5 — Fault Recovery & Consistency

Cross-cutting checks and recovery across ingestion, logs and index

The persisted log file and inverted-index file are data artifacts, not separate engines.

## 5. Engine responsibilities

### E1 — Concurrent Log Processing & Persistence Engine

Owner: Navya Sastry THM\
Subject area: Operating Systems and Systems Programming

Responsibilities:

- Support multiple independent log producer processes.
- Ingest newly generated log records.
- Continuously detect newly appended records through log tailing.
- Buffer and persist log records safely.
- Coordinate communication between producers and downstream processes using IPC.
- Help prevent lost or inconsistent records during concurrent ingestion.

### E2 — Persistent Inverted Indexing Engine

Owner: K Sree Vaishnavi\
Subject area: Data Structures and Algorithms

Responsibilities:

- Tokenize log messages.
- Build and maintain an inverted index mapping terms to record IDs.
- Use suitable data structures, such as hash maps and posting lists.
- Persist the index and reload it.
- Support incremental updates and safe rebuilding.
- Verify that indexed terms map to the correct records.

### E3 — Indexed Query Retrieval Engine

Owner: Anish S Naik\
Subject area: DBMS and Data Structures and Algorithms

Responsibilities:

- Retrieve matching records using the inverted index.
- Support searches by term, severity and time range.
- Define and test query semantics and filter combinations.
- Collect expected results for a labelled evaluation dataset.
- Measure precision, recall, query latency and throughput.

### E4 — Network Query Service Engine

Owner: Gaurav P Mukkannavar\
Subject area: Computer Networks

Responsibilities:

- Expose an HTTP API for search requests.
- Receive search terms and filter parameters.
- Validate client requests.
- Call E3 to retrieve matching records.
- Return structured results and appropriate error responses.

### E5 — Fault Recovery & Consistency Engine

Owner: Shared team responsibility; coordinated by Gaurav

Responsibilities:

- Handle supported partial or corrupted writes.
- Recover a usable state after relevant process or write failures.
- Validate persisted log data.
- Rebuild or reconcile the derived index when needed.
- Check consistency between stored logs and the index.
- Test failure scenarios across engine boundaries.

## 6. Functional requirements

| ID    | Requirement                                                                                              | Priority  | Assigned engine   |
| ----- | -------------------------------------------------------------------------------------------------------- | --------- | ----------------- |
| FR-01 | Support multiple independent log producer processes concurrently.                                        | Mandatory | E1                |
| FR-02 | Continuously ingest new records, including newly appended records through log tailing.                   | Mandatory | E1                |
| FR-03 | Maintain an inverted index for ingested logs.                                                            | Mandatory | E2                |
| FR-04 | Support IPC among producer, indexer and query-server processes.                                          | Mandatory | E1, cross-cutting |
| FR-05 | Handle partial/corrupted writes caused by process or write failures and recover a usable indexing state. | Mandatory | E5                |
| FR-06 | Provide an HTTP API for log-search/filter requests.                                                      | Mandatory | E4                |
| FR-07 | Search by term, severity and time range.                                                                 | Mandatory | E3                |
| FR-08 | Reliably synchronize concurrent producers and the indexer without lost or inconsistent updates.          | Challenge | E1 / E2           |
| FR-09 | Collect query-result data to evaluate precision and recall.                                              | Challenge | E3                |

## 7. Nonfunctional requirements

These are acceptance targets, not results already achieved.

| ID     | Requirement             | Target                                                                           |
| ------ | ----------------------- | -------------------------------------------------------------------------------- |
| NFR-01 | Query latency           | Search results within 2 seconds per query                                        |
| NFR-02 | Indexing throughput     | At least 1,000 records/second continuously for 60 seconds                        |
| NFR-03 | Benchmark repeatability | Run each benchmark 5 times; report average, minimum and maximum latency          |
| NFR-04 | Concurrent ingestion    | 5 concurrent producers with combined throughput of at least 1,000 records/second |
| NFR-05 | Search quality          | Precision and recall each at least 90% on a defined labelled dataset             |
| NFR-06 | Availability            | At least 99% during a controlled 2-hour test                                     |
| NFR-07 | Record integrity        | 0% record loss across 100,000 records from 5 concurrent producers                |

## 8. Dataset and data handling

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

Data-handling requirements:

- Preserve source attribution where available.
- Inspect CSV headers and formats before implementing the importer.
- Decide how to handle missing fields, malformed records and duplicates.
- Normalize severity and timestamps consistently.
- Keep the original dataset unchanged.
- Define labelled expected results for precision and recall evaluation.

The SQL database assets and the persistent inverted index serve different purposes unless the final design explicitly integrates them.

## 9. Query requirements and design decisions

The implementation must support term, severity and time-range filtering. Before final testing, the team should also document:

- Whether multiple terms use AND or OR semantics.
- Whether matching is case-insensitive.
- How punctuation and structured log fields are tokenized.
- How missing or unrecognized severity values are handled.
- Timestamp format, timezone and time-range boundaries.
- Result ordering and pagination, if required.
- HTTP error behavior for invalid parameters.
- How record IDs and duplicate records are handled.

## 10. Testing and acceptance plan

| Test area                  | What to verify                                                                    |
| -------------------------- | --------------------------------------------------------------------------------- |
| Record parsing             | Valid records parse and serialize correctly; malformed records are handled safely |
| Index correctness          | Known terms map to expected record IDs                                            |
| Query correctness          | Search and filters return expected records                                        |
| Concurrent ingestion       | Five producers' generated and persisted records are reconciled                    |
| IPC                        | Communication, errors, retries and shutdown behave correctly                      |
| HTTP                       | Valid requests, invalid parameters, empty results and errors are handled          |
| Recovery                   | Incomplete records, corrupted indexes and simulated failures are tested           |
| Performance                | Five benchmark repetitions, latency summaries and throughput                      |
| Search quality             | Precision and recall on labelled queries                                          |
| Availability and integrity | Two-hour controlled test and 100,000 records across five producers                |

The team should record measured results and test conditions rather than report targets as achieved without evidence.

## 11. Six-week implementation plan

Week 1 — Setup and shared interfaces

- Set up builds, Git workflow and tests.
- Agree on log-record, query and result formats.
- Demonstrate a minimal end-to-end example.

Week 2 — E1 ingestion and persistence

- Implement concurrent producers and safe appends.
- Add live log tailing and IPC.
- Test record counts and integrity.

Week 3 — E2 persistent indexing

- Implement tokenization, posting lists and persistence.
- Add reload and incremental update behavior.
- Validate mappings.

Week 4 — E3 query and evaluation

- Implement term, severity and time filters.
- Define query semantics.
- Build labelled test data and benchmarks.

Week 5 — E4 HTTP and shared E5 recovery

- Complete request validation and structured responses.
- Inject partial-write and process failures.
- Verify recovery and consistency.

Week 6 — Integration and acceptance

- Run functional and nonfunctional tests.
- Test 100,000 records from five concurrent producers.
- Run five benchmark repetitions.
- Prepare the demonstration, report and limitations.

## 12. Deliverables

- C++17 source code and build instructions.
- Working ingestion, indexing, query, HTTP and recovery components.
- Automated tests and reproducible benchmark procedures.
- Dataset preparation notes and labelled evaluation data.
- Measured performance and search-quality results.
- Documentation covering architecture, interfaces, recovery guarantees and limitations.

## 13. Definition of done

The project is complete when the mandatory functional requirements are implemented and tested, challenge requirements are addressed and measured, and any unmet targets are documented.

A successful build and passing basic unit tests are a good start, but they do not by themselves prove that the full project requirements are satisfied.