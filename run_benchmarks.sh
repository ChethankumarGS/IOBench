#!/usr/bin/env bash
# IOBench runner: build, run the workload matrix on two mount points, analyse.
set -euo pipefail
BLOCKS="${1:-16384}"   # 64 MiB at 4K blocks
g++ -O2 -pthread -o iobench src/iobench.cpp
./iobench "$HOME" "$BLOCKS" > results/run_home.csv
./iobench /tmp "$BLOCKS" > results/run_tmp.csv
python3 analysis/analyze.py results/run_home.csv results/run_tmp.csv
echo "results in results/ (summary.csv, throughput.png)"
