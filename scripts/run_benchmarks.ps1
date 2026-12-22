<#
Runs the timing set for EXP-1 to EXP-5 and saves one CSV in results\.

  Cluster (from the master laptop):  .\scripts\run_benchmarks.ps1
  Test on one laptop:                .\scripts\run_benchmarks.ps1 -Local -Quick
  Show the commands only:            .\scripts\run_benchmarks.ps1 -DryRun

-Local results are saved as local_*.csv. They are NOT cluster results.
#>
param(
    [int]$Repeats = 5,
    [string]$ExeDir,
    [string]$Mpiexec = 'mpiexec',
    [switch]$Local,
    [switch]$Quick,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$maxNodes = 3
$tasks = 'BasicStats', 'Histogram', 'Sorting', 'PearsonCorrelation', 'MovingAverage', 'OutlierDetection', 'Total'

if (-not $ExeDir) { if ($Local) { $ExeDir = Join-Path $root 'bin' } else { $ExeDir = 'C:\mpi' } }
$seqExe = Join-Path $ExeDir 'sequential_analytics.exe'
$mpiExe = Join-Path $ExeDir 'mpi_analytics.exe'

$ips = @()
if (-not $Local) {
    $ips = @(Get-Content (Join-Path $root 'hostfile.txt') |
        ForEach-Object { ($_ -replace '#.*', '').Trim() } | Where-Object { $_ } |
        ForEach-Object { ($_ -split '\s+')[0] })
    if ($ips.Count -lt $maxNodes) { throw "hostfile.txt has $($ips.Count) address(es); $maxNodes are needed." }
}
if (-not $DryRun) {
    foreach ($f in $seqExe, $mpiExe) { if (-not (Test-Path $f)) { throw "Missing program: $f" } }
    if (-not (Get-Command $Mpiexec -ErrorAction SilentlyContinue)) { throw 'mpiexec not found. Install MS-MPI and open a new terminal.' }
}

# Plan: sequential and full-cluster MPI at every size, then fewer nodes at 10M (EXP-5).
if ($Quick) { $sizes = @(1000000); $scaleSize = 1000000; $Repeats = 1 }
else { $sizes = @(1000000, 10000000, 100000000); $scaleSize = 10000000 }
$plan = @()
foreach ($n in $sizes) { $plan += [pscustomobject]@{ Program = 'sequential'; N = $n; Nodes = 1 } }
foreach ($n in $sizes) { $plan += [pscustomobject]@{ Program = 'mpi'; N = $n; Nodes = $maxNodes } }
foreach ($p in 1, 2) { $plan += [pscustomobject]@{ Program = 'mpi'; N = $scaleSize; Nodes = $p } }

if ($Local) { $prefix = 'local' } else { $prefix = 'cluster' }
$csv = Join-Path $root ("results\{0}_{1}.csv" -f $prefix, (Get-Date -Format 'yyyyMMdd_HHmmss'))
$log = [IO.Path]::ChangeExtension($csv, '.log')
if (-not $DryRun) { 'program,N,nodes,run,task,time_ms,comm_ms,compute_ms' | Set-Content $csv -Encoding ASCII }

$failed = @()
$mismatch = @()
$expected = @{}
$inv = [Globalization.CultureInfo]::InvariantCulture
foreach ($c in $plan) {
    foreach ($run in 1..$Repeats) {
        if ($c.Program -eq 'sequential') { $exe = $seqExe; $cmdArgs = @($c.N) }
        else {
            $exe = $Mpiexec
            if ($Local) { $where = @('-n', $c.Nodes) }
            else {
                $where = @('-hosts', $c.Nodes)
                foreach ($ip in $ips[0..($c.Nodes - 1)]) { $where += $ip, 1 }
            }
            $cmdArgs = $where + @('-wdir', $ExeDir, $mpiExe, $c.N)
        }
        $label = "$($c.Program) N=$($c.N) nodes=$($c.Nodes) run=$run"
        Write-Host "== $label" -ForegroundColor Cyan
        if ($DryRun) { Write-Host "$exe $cmdArgs"; continue }

        # The programs append to their own CSV in the working folder (on the master).
        # Read only the rows this run added, then save them with the run number.
        $own = Join-Path $ExeDir "$($c.Program)_timings.csv"
        $before = 0
        if (Test-Path $own) { $before = @(Import-Csv $own).Count }
        Push-Location $ExeDir
        try { & $exe @cmdArgs | Tee-Object -Variable output | Out-Host; $code = $LASTEXITCODE }
        finally { Pop-Location }
        "== $label", $output | Out-File $log -Append -Encoding utf8

        $rows = @()
        if (Test-Path $own) { $rows = @(Import-Csv $own | Select-Object -Skip $before) }
        $missing = @($tasks | Where-Object { $rows.task -notcontains $_ })
        if ($code -ne 0) { $failed += "$label (exit code $code)"; continue }
        if ($missing) { $failed += "$label (missing CSV rows: $($missing -join ', '))"; continue }

        $commSum = 0.0; $totalComm = 0.0
        $lines = @(foreach ($r in $rows) {
            $time = [double]::Parse($r.time_ms, $inv); $comm = 0.0
            if ($c.Program -eq 'mpi') { $comm = [double]::Parse($r.comm_ms, $inv) }
            if ($r.task -eq 'Total') { $totalComm = $comm } else { $commSum += $comm }
            [string]::Format($inv, '{0},{1},{2},{3},{4},{5:F3},{6:F3},{7:F3}',
                $c.Program, $c.N, $c.Nodes, $run, $r.task, $time, $comm, ($time - $comm))
        })
        if ($c.Program -eq 'mpi') {
            # Total comm = scatter + each task's comm, so scatter is what is left over.
            $lines += [string]::Format($inv, 'mpi,{0},{1},{2},Scatter,{3:F3},{3:F3},0.000', $c.N, $c.Nodes, $run, ($totalComm - $commSum))
        }
        $lines | Add-Content $csv -Encoding ASCII

        # Compare the printed answers (the indented lines) with the sequential run.
        $answers = (@($output | Where-Object { $_ -match '^  ' }) -join "`n")
        if ($c.Program -eq 'sequential') { $expected["$($c.N)"] = $answers }
        elseif ($answers -ne $expected["$($c.N)"]) { $mismatch += $label }
    }
}
if ($DryRun) { return }
Write-Host "Saved: $csv"
if ($failed) {
    Write-Host "FAILED RUNS - do not use these timings:" -ForegroundColor Red
    $failed | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    exit 1
}
if ($mismatch) {
    Write-Host 'CHECK: printed answers differ from sequential (see the .log file):' -ForegroundColor Yellow
    $mismatch | ForEach-Object { Write-Host "  $_" -ForegroundColor Yellow }
} else { Write-Host 'MPI answers match sequential.' -ForegroundColor Green }
Write-Host 'All runs completed.' -ForegroundColor Green
