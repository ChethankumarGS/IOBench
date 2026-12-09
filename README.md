# IOBench — Storage & Caching Workload Profiler

A small, honest storage benchmark for Linux: a multithreaded C++ engine that
measures sequential vs random read/write IOPS, p99 latency and throughput,
plus a lock-free SPSC ring-buffer batched writer so you can see what batching
actually buys you on your own hardware. A Python/pandas analysis pass turns
the raw CSVs into a summary table and charts.

## What it measures

| Workload | What happens |
|---|---|
| `seq_write` | 4K sequential `pwrite` + `fsync` |
| `seq_write_ringbuf` | producer pushes 4K blocks into a 1024-slot lock-free ring, consumer thread drains with `write` |
| `seq_read` | 4K sequential `pread` |
| `rand_read` | 4K random-offset `pread` |
| `rand_write` | 4K random-offset `pwrite` |

## Build & run

```bash
./run_benchmarks.sh          # builds, runs the matrix, analyses
# or manually:
g++ -O2 -pthread -o iobench src/iobench.cpp
./iobench /path/to/mount 16384   # dir, block count (16384 = 64 MiB)
python3 analysis/analyze.py results/run_home.csv results/run_tmp.csv
```

## Measured results (this machine, Linux container, ext4, 64 MiB per pass)

| mode | mean IOPS | p99 latency (µs) | throughput (MB/s) |
|---|---|---|---|
| seq_read | 1,299,530 | 3.6 | 5,323 |
| rand_read | 1,199,730 | 3.1 | 4,914 |
| seq_write | 210,326 | 6.0 | 861 |
| rand_write | 169,469 | 4.4 | 694 |
| seq_write_ringbuf | 195,462 | — | 801 |

Ring-buffer batching vs direct sequential write on this hardware: **-7.1%**.
Honest takeaway: on a page-cache-dominated NVMe-class disk the extra memcpy
costs more than batching saves; the win shows up on direct-I/O or slow
spindles, which is exactly the kind of workload-dependent behaviour this tool
exists to surface. Numbers vary by machine — run it yourself.

## Layout

- `src/iobench.cpp` — benchmark engine (C++17, pthreads, POSIX I/O)
- `analysis/analyze.py` — pandas summary + matplotlib charts
- `run_benchmarks.sh` — one-command build/run/analyse
- `results/` — captured CSVs and chart from the run above
- `docs/` — the results report page (live link in the repo About)
