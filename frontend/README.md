# Multiprocess Log Search System — React Frontend Dashboard

This is a modern **React 18 + Vite + Tailwind CSS** application created to demonstrate the **Operating Systems (E1)** and **Data Structures (E2)** engines of the **Multiprocess Log Search System** to **Dr. Sujata C**.

---

## 1. Quick Start / How to Run

### Option A: Vite Development Server (Hot Reload)
Open your terminal in the `frontend` folder:
```powershell
cd frontend
npm.cmd run dev
```
*(On Windows PowerShell, use `npm.cmd` if PowerShell execution policy blocks `npm.ps1`).*

The app will open automatically at: **`http://localhost:3000`**

---

### Option B: Built Production Version (Fastest & Zero Dev Server Lag)
The production bundle is already pre-compiled into `frontend/dist/`. You can serve it with Python:
```powershell
python frontend/server.py
```
This opens **`http://localhost:8000`** in your browser instantly.

---

### Option C: Rebuild the React App
If you make changes to any `.jsx` file:
```powershell
cd frontend
npm.cmd run build
```

---

## 2. Project Structure

```text
frontend/
├── dist/                          # Pre-compiled production React build
├── src/
│   ├── components/
│   │   ├── Navbar.jsx             # Top bar, engine tabs (E1, E2, E3), play/pause controls
│   │   ├── E1IngestionPipeline.jsx# Pictorial E1 pipeline (LockFileEx, Flush, Named Event)
│   │   ├── E2IndexInspector.jsx   # Inverted index dictionary, Checkpoint V2 card
│   │   └── E3SearchPreview.jsx    # Real-time search query tester & severity filter
│   ├── App.jsx                    # Root component with simulation state & tokenizer
│   ├── index.css                  # Tailwind styles & scrollbars
│   └── main.jsx                   # React 18 DOM mount
├── package.json                   # Dependencies (React 18, Vite 6, Tailwind, Lucide)
├── tailwind.config.js             # Tailwind configuration
├── vite.config.js                 # Vite configuration (port 3000)
├── server.py                      # Standalone Python web server
└── standalone.html                # Backup single-file HTML version
```

---

## 3. What the React Dashboard Demonstrates to Mam

### ⚡ Tab 1: E1 Concurrency Pipeline (Navya's Engine — OS Focus)
- **Configurable Producer Pool (2 to 50 Processes)**:
  - Supports testing minimal contention (2 producers) up to extreme stress test (50 concurrent producers).
  - Quick presets: `2 Procs`, `5 Procs`, `10 Procs`, `20 Procs`, and `⚡ 50 Procs`.
  - Continuous slider & number input allowing any process count between 2 and 50.
  - Adaptive process matrix grid: Automatically switches from a 2-column spacious view for 2 processes up to a dense 10x5 grid for 50 processes.
1. **Partitioned Deterministic ID Generation**:
   $$\text{id} = (\text{producer\_id} \times 10^8) + \text{seq}$$
   *Proof*: Shows non-overlapping partitions (Producer 1 gets $100000001+$, Producer 2 gets $200000001+$, Producer 50 gets $5000000001+$) guaranteeing zero ID collisions without a central coordination bottleneck.
2. **Win32 Kernel File Locking (`LockFileEx`)**:
   *Proof*: Shows an exclusive lock (`LOCKFILE_EXCLUSIVE_LOCK`) acquired across byte 0 to `MAXDWORD`. Competitors are visually shown suspended in the kernel wait queue.
3. **Atomic Seek & Write (`SetFilePointerEx` + `WriteFile`)**:
   *Proof*: Shows atomic seek to `FILE_END` and complete 5-field TSV record serialization ending in `\n`.
4. **Durable Disk Flushing (`FlushFileBuffers`)**:
   *Proof*: Visualizes the Windows kernel memory cache being committed to persistent NVMe/HDD storage before releasing the lock (Win32 equivalent of `fsync`).
5. **Lock Relinquishment (`UnlockFileEx`)**:
   *Proof*: Shows the exclusive lock released and the next queued producer process waking up.
6. **IPC Signal Broadcast (`SetEvent`)**:
   *Proof*: Visualizes the Win32 Named Event (`"Local\LogSearch_NewRecords_Event"`) pulsing across the IPC bus to wake up E2's `WaitForSingleObject()`.

---

### 📚 Tab 2: E2 Inverted Index & Checkpoint V2 (Vaishnavi's Engine — DSA Focus)
1. **Inverted Index Explorer**: Interactive table of $\mathcal{O}(\log |\Sigma|)$ dictionary terms mapping to ascending posting lists (`std::map<string, set<uint64_t>>`).
2. **`CHECKPOINT_V2` State**: Real-time inspection of `log_offset`, `indexed_records`, `last_record_id`, `index_size`, 64-bit FNV-1a checksum, and log prefix fingerprint.
3. **Incremental Indexing Benchmark**: Shows how E2 only indexes new records from `cp.log_offset` in $< 0.8\text{ ms}$, vs a full rebuild which takes $\sim 42\text{ ms}$.
4. **2-Phase Atomic Replacement**: Visualizes `index.tsv.tmp` and `checkpoint.tmp` atomic replacement using `MoveFileExA` with crash-resilient fallback.

---

### 🔍 Tab 3: E3 Search Preview (Anish's Engine — Retrieval Focus)
1. **Case-Insensitive Single Token Search**: Demonstrates `lower(q.term)` lookup in $\mathcal{O}(\log |\Sigma|)$.
2. **Secondary Filtering**: Real-time severity matching and document resolution without scanning the full log sequentially.
