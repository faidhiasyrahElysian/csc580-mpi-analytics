# CSC580: Distributed Data Analytics with MPI

Six analytics tasks in sequential C++ and MS-MPI, compared on a 3-laptop Windows cluster.

| Path | Purpose |
|---|---|
| `src/` | `sequential_analytics.cpp` and `mpi_analytics.cpp` (Member 2) |
| `build.bat` | Builds both programs into `bin/` |
| `hostfile.txt` | Laptop IPs, master first |
| `scripts/run_benchmarks.ps1` | Runs EXP-1 to EXP-5 timings (Member 1) |
| `results/` | CSV timings, used for the charts (Member 3) |

## Programs and CSV format

Arguments for both programs: `<N> [bins] [window]`, for example `mpi_analytics.exe 10000000 10 5`.
Defaults: 10 bins, window of 5. Each program appends to its own CSV in the folder it runs in
(`sequential_timings.csv` or `mpi_timings.csv`).

`run_benchmarks.ps1` combines those into one file in `results/`, which is the one to use for charts:

```
program,N,nodes,run,task,time_ms,comm_ms,compute_ms
```

- `task`: `BasicStats`, `Histogram`, `Sorting`, `PearsonCorrelation`, `MovingAverage`,
  `OutlierDetection`, `Total`. MPI also has `Scatter` (sending out the data).
- MPI times are measured on rank 0. `comm_ms` includes time spent waiting for other laptops.
- `Total` excludes data generation in both programs. For MPI it includes `Scatter`.

## Run

1. `.\build.bat`, then copy both `.exe` files to `C:\mpi` on every laptop.
2. Test on one laptop:
   `powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1 -Local -Quick`
3. Fill in `hostfile.txt`, then run on the cluster from the master laptop:
   `powershell -ExecutionPolicy Bypass -File scripts\run_benchmarks.ps1`

`local_*.csv` files come from one laptop and must not be reported as cluster results.

## AI use disclosure

`build.bat`, `scripts/run_benchmarks.ps1` and this README were generated with Claude (Anthropic).
Member 2 wrote the C++ programs in `src/` with AI assistance for part of the code.
Update this section if AI is used for anything else.
