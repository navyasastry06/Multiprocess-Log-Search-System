# ==============================================================================
# E1 DEMO: Concurrent Multi-Producer Ingestion with Win32 File Locking
# Engine: E1 - Concurrent Log Processing & Persistence Engine
# Owner: Navya Sastry THM (01FE24BCS065)
# Subject: Operating Systems & Systems Programming
# ==============================================================================

param (
    [int]$NumProducers = 0,
    [int]$RecordsPerProducer = 0
)

Write-Host "======================================================================" -ForegroundColor Cyan
Write-Host "       E1 DEMO: MULTI-PROCESS CONCURRENT LOG INGESTION SYSTEM        " -ForegroundColor Cyan
Write-Host "       Owner: Navya Sastry THM (01FE24BCS065) | Engine: E1 (OS)       " -ForegroundColor Yellow
Write-Host "======================================================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "Demonstrating:" -ForegroundColor Green
Write-Host " [1] Win32 Exclusive File Locking (LockFileEx / UnlockFileEx)"
Write-Host " [2] Atomic End-Of-File Appends (SetFilePointerEx)"
Write-Host " [3] Durable Disk Persistence (FlushFileBuffers)"
Write-Host " [4] Non-colliding Partitioned IDs (producer_id * 10^8 + seq)"
Write-Host " [5] IPC Reactive Signaling (Local\LogSearch_NewRecords_Event)"
Write-Host ""

# Allow interactive manual entry if not supplied via arguments
if ($NumProducers -le 0) {
    $promptP = Read-Host "Enter number of concurrent producer processes [press Enter for default 5]"
    if ([string]::IsNullOrWhiteSpace($promptP)) {
        $NumProducers = 5
    } else {
        $NumProducers = [int]$promptP
    }
}

if ($RecordsPerProducer -le 0) {
    $promptR = Read-Host "Enter records per producer [press Enter for default 500]"
    if ([string]::IsNullOrWhiteSpace($promptR)) {
        $RecordsPerProducer = 500
    } else {
        $RecordsPerProducer = [int]$promptR
    }
}

$SCRIPT_DIR = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $SCRIPT_DIR

$EXE = ".\build\logsearch.exe"
if (-not (Test-Path $EXE)) {
    Write-Host "[ERROR] Binary $EXE not found! Please build the backend first." -ForegroundColor Red
    exit 1
}

$DEMO_LOG = ".\data\demo_concurrent_logs.tsv"
if (Test-Path $DEMO_LOG) {
    Remove-Item $DEMO_LOG -Force
}

$TOTAL_EXPECTED = $NumProducers * $RecordsPerProducer

Write-Host ""
Write-Host ">>> Configuration:" -ForegroundColor Cyan
Write-Host "    Concurrent Processes: $NumProducers" -ForegroundColor Yellow
Write-Host "    Records Per Process:  $RecordsPerProducer" -ForegroundColor Yellow
Write-Host "    Total Records Target: $TOTAL_EXPECTED" -ForegroundColor Yellow
Write-Host "    Target File:          $DEMO_LOG"
Write-Host ""
Write-Host ">>> Spawning $NumProducers OS processes in parallel..." -ForegroundColor Cyan

$StopWatch = [System.Diagnostics.Stopwatch]::StartNew()

$procs = @()
for ($p = 1; $p -le $NumProducers; $p++) {
    $proc = Start-Process -FilePath $EXE -ArgumentList "produce `"$DEMO_LOG`" $RecordsPerProducer $p" -PassThru -NoNewWindow
    $procs += $proc
    if ($NumProducers -le 10) {
        Write-Host "  -> Started Producer PID: $($proc.Id) (Producer ID: $p)" -ForegroundColor Gray
    }
}

if ($NumProducers -gt 10) {
    Write-Host "  -> Successfully launched all $NumProducers independent OS processes!" -ForegroundColor Gray
}

Write-Host ""
Write-Host "Waiting for all $NumProducers processes to finish concurrent writes..." -ForegroundColor Yellow
foreach ($proc in $procs) {
    $proc.WaitForExit()
}

$StopWatch.Stop()
$ElapsedMs = $StopWatch.ElapsedMilliseconds
$Throughput = [math]::Round(($TOTAL_EXPECTED / ($ElapsedMs / 1000.0)), 2)

Write-Host ""
Write-Host "======================================================================" -ForegroundColor Cyan
Write-Host "                       VERIFICATION & AUDIT                          " -ForegroundColor Cyan
Write-Host "======================================================================" -ForegroundColor Cyan

if (-not (Test-Path $DEMO_LOG)) {
    Write-Host "[FAIL] Log file was not created!" -ForegroundColor Red
    exit 1
}

$Lines = Get-Content $DEMO_LOG
$ActualTotal = $Lines.Count

Write-Host "Total Records Written: $ActualTotal / $TOTAL_EXPECTED" -ForegroundColor $(if ($ActualTotal -eq $TOTAL_EXPECTED) { "Green" } else { "Red" })
Write-Host "Execution Time:        $ElapsedMs ms" -ForegroundColor White
Write-Host "Ingestion Throughput:  $Throughput records/sec" -ForegroundColor Magenta

# Validate integrity of every line
$ProducerCounts = @{}
for ($p = 1; $p -le $NumProducers; $p++) {
    $ProducerCounts[$p] = 0
}

$UniqueIds = @{}
$TornLines = 0

foreach ($line in $Lines) {
    $parts = $line -split "`t"
    if ($parts.Count -ne 5) {
        $TornLines++
        continue
    }
    $id = [uint64]$parts[0]
    $producerId = [int]($id / 100000000)
    if ($ProducerCounts.ContainsKey($producerId)) {
        $ProducerCounts[$producerId]++
    }
    $UniqueIds[$id] = $true
}

Write-Host ""
Write-Host "Audit Results:" -ForegroundColor Yellow

$allProducersCorrect = $true
if ($NumProducers -le 15) {
    for ($p = 1; $p -le $NumProducers; $p++) {
        $c = $ProducerCounts[$p]
        $color = if ($c -eq $RecordsPerProducer) { "Green" } else { "Red"; $allProducersCorrect = $false }
        Write-Host "  * Producer ${p}: $c / $RecordsPerProducer records confirmed" -ForegroundColor $color
    }
} else {
    for ($p = 1; $p -le $NumProducers; $p++) {
        if ($ProducerCounts[$p] -ne $RecordsPerProducer) {
            $allProducersCorrect = $false
        }
    }
    if ($allProducersCorrect) {
        Write-Host "  * All $NumProducers individual producers verified: each produced exactly $RecordsPerProducer records (PASS)" -ForegroundColor Green
    } else {
        Write-Host "  * Producer record count mismatch detected!" -ForegroundColor Red
    }
}

Write-Host ""
Write-Host "  * Duplicate Record IDs: $(if ($UniqueIds.Count -eq $TOTAL_EXPECTED) { '0 (PASS)' } else { 'DETECTED (FAIL)' })" -ForegroundColor $(if ($UniqueIds.Count -eq $TOTAL_EXPECTED) { "Green" } else { "Red" })
Write-Host "  * Torn / Interleaved Lines: $(if ($TornLines -eq 0) { '0 (PASS)' } else { "$TornLines (FAIL)" })" -ForegroundColor $(if ($TornLines -eq 0) { "Green" } else { "Red" })
Write-Host ""

if ($ActualTotal -eq $TOTAL_EXPECTED -and $TornLines -eq 0 -and $UniqueIds.Count -eq $TOTAL_EXPECTED -and $allProducersCorrect) {
    Write-Host ">>> DEMO STATUS: ALL TESTS PASSED (100% INTEGRITY UNDER CONCURRENCY) <<<" -ForegroundColor Green
} else {
    Write-Host ">>> DEMO STATUS: INTEGRITY FAILED <<<" -ForegroundColor Red
}
Write-Host "======================================================================" -ForegroundColor Cyan
