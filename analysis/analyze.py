#!/usr/bin/env python3
"""IOBench analysis: load benchmark CSVs, summarise with pandas, plot charts."""
import sys
import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

def main(paths):
    df = pd.concat([pd.read_csv(p).assign(run=p) for p in paths], ignore_index=True)
    df["block_kib"] = 4
    summary = df.groupby("mode").agg(
        mean_iops=("iops", "mean"),
        p99_us=("p99_us", "max"),
        mean_mb_s=("mb_per_s", "mean"),
    ).round(1)
    print(summary.to_string())

    fig, ax = plt.subplots(1, 2, figsize=(11, 4))
    summary["mean_iops"].plot.bar(ax=ax[0], color="#1a3fa0")
    ax[0].set_title("Mean IOPS by workload"); ax[0].set_ylabel("IOPS")
    ax[0].tick_params(axis="x", rotation=30)
    summary["mean_mb_s"].plot.bar(ax=ax[1], color="#0a7a3d")
    ax[1].set_title("Mean throughput by workload"); ax[1].set_ylabel("MB/s")
    ax[1].tick_params(axis="x", rotation=30)
    fig.tight_layout()
    fig.savefig("results/throughput.png", dpi=120)

    seq = summary.loc["seq_write", "mean_iops"]
    rb = summary.loc["seq_write_ringbuf", "mean_iops"]
    delta = (rb - seq) / seq * 100
    print(f"ring-buffer batching vs direct sequential write: {delta:+.1f}%")
    summary.to_csv("results/summary.csv")

if __name__ == "__main__":
    main(sys.argv[1:] or ["results/run_home.csv", "results/run_tmp.csv"])
