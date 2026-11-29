#!/usr/bin/env python3
"""Generate publication-grade summary charts from committed benchmark results.

Reads:
  - results/benchmarks-20261128-043626.json (post-fix medians & payload sizes)
  - results/benchmarks-20261128-035300.json (pre-fix FlatBuffers encode medians)
  - results/allocs-per-op-20261128-043626.txt (heap allocations per operation)

Writes:
  - results/summary.png (Large-batch latency & heap allocations)
  - results/payload_and_fix.png (Payload size ratio & FlatBuffers encoder fix)
"""

from __future__ import annotations

import json
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

REPO_ROOT = Path(__file__).resolve().parent.parent
RESULTS_DIR = REPO_ROOT / "results"

AFTER_JSON = RESULTS_DIR / "benchmarks-20261128-043626.json"
BEFORE_JSON = RESULTS_DIR / "benchmarks-20261128-035300.json"
ALLOCS_TXT = RESULTS_DIR / "allocs-per-op-20261128-043626.txt"

BLUE = "#2563EB"       # FlatBuffers focal
TEAL = "#0F766E"       # FlatBuffers secondary (presized / verified)
SLATE = "#94A3B8"      # Protobuf default
DARK_SLATE = "#475569" # Protobuf arena

plt.rcParams.update({
    "figure.facecolor": "white",
    "axes.facecolor": "white",
    "axes.spines.top": False,
    "axes.spines.right": False,
    "axes.edgecolor": "#CBD5E1",
    "axes.grid": True,
    "axes.axisbelow": True,
    "grid.color": "#F1F5F9",
    "grid.linewidth": 0.9,
    "font.sans-serif": ["Inter", "Helvetica Neue", "DejaVu Sans"],
    "font.size": 10.5,
    "axes.titlesize": 12,
    "axes.titleweight": "bold",
    "axes.labelsize": 10.5,
    "xtick.labelsize": 9.5,
    "ytick.labelsize": 9.5,
})


def load_medians(path: Path) -> tuple[dict[str, float], dict[str, float]]:
    data = json.loads(path.read_text(encoding="utf-8"))
    cpu_us: dict[str, float] = {}
    payload_bytes: dict[str, float] = {}
    for row in data["benchmarks"]:
        if row.get("aggregate_name") != "median":
            continue
        name = row["name"].removesuffix("_median")
        cpu_us[name] = row["cpu_time"] / 1000.0  # ns -> us
        if "payload_bytes" in row:
            payload_bytes[name] = float(row["payload_bytes"])
    return cpu_us, payload_bytes


def load_allocs(path: Path) -> dict[str, float]:
    out: dict[str, float] = {}
    for line in path.read_text(encoding="utf-8").splitlines()[1:]:
        parts = line.split()
        if len(parts) == 2:
            out[parts[0]] = float(parts[1])
    return out


def plot_summary(cpu_us: dict[str, float], allocs: dict[str, float]) -> None:
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(13.4, 5.2), gridspec_kw={"width_ratios": [1.2, 1]})
    fig.subplots_adjust(wspace=0.62, top=0.80, bottom=0.14, left=0.20, right=0.96)

    # Panel 1: Large workload median CPU time (us)
    latency_items = [
        ("Encode: Protobuf", cpu_us["BM_EncodeProtobuf/1000/5000"], SLATE),
        ("Encode: Protobuf (arena)", cpu_us["BM_EncodeProtobufArena/1000/5000"], DARK_SLATE),
        ("Encode: FlatBuffers", cpu_us["BM_EncodeFlatBuffers/1000/5000"], BLUE),
        ("Encode: FlatBuffers (presized)", cpu_us["BM_EncodeFlatBuffersPresized/1000/5000"], TEAL),
        ("Full read: Protobuf", cpu_us["BM_ParseAndReadFullProtobuf/1000/5000"], SLATE),
        ("Full read: Protobuf (arena)", cpu_us["BM_ParseAndReadFullProtobufArena/1000/5000"], DARK_SLATE),
        ("Full read: FlatBuffers (verify)", cpu_us["BM_VerifyAndReadFullFlatBuffers/1000/5000"], TEAL),
        ("Full read: FlatBuffers", cpu_us["BM_ReadFullFlatBuffers/1000/5000"], BLUE),
        ("Partial read: Protobuf (arena)", cpu_us["BM_ParseAndReadPartialProtobufArena/1000/5000"], DARK_SLATE),
        ("Partial read: FlatBuffers", cpu_us["BM_ReadPartialFlatBuffers/1000/5000"], BLUE),
    ]
    labels = [x[0] for x in latency_items][::-1]
    vals = [x[1] for x in latency_items][::-1]
    colors = [x[2] for x in latency_items][::-1]
    y = np.arange(len(labels))

    ax1.barh(y, vals, color=colors, height=0.68)
    ax1.set_yticks(y, labels)
    ax1.set_xlabel("Median CPU time (µs, lower is faster)")
    ax1.set_title("Large-batch latency (1,000 metrics, 5,000 logs)", loc="left", pad=10)
    ax1.set_xlim(0, max(vals) * 1.24)
    ax1.grid(axis="y", visible=False)

    for yi, v in zip(y, vals):
        txt = f"{v * 1000:.1f} ns" if v < 1.0 else f"{v:,.0f} µs"
        ax1.text(v + max(vals) * 0.02, yi, txt, va="center", ha="left", fontsize=9, color="#1E293B")

    # Panel 2: Heap allocations per Large operation
    alloc_items = [
        ("Encode: Protobuf", allocs["BM_EncodeProtobuf/1000/5000"], SLATE),
        ("Encode: Protobuf (arena)", allocs["BM_EncodeProtobufArena/1000/5000"], DARK_SLATE),
        ("Encode: FlatBuffers", allocs["BM_EncodeFlatBuffers/1000/5000"], BLUE),
        ("Encode: FlatBuffers (presized)", allocs["BM_EncodeFlatBuffersPresized/1000/5000"], TEAL),
        ("Read: Protobuf", allocs["BM_ParseAndReadFullProtobuf/1000/5000"], SLATE),
        ("Read: Protobuf (arena)", allocs["BM_ParseAndReadFullProtobufArena/1000/5000"], DARK_SLATE),
        ("Read: FlatBuffers (all modes)", allocs["BM_ReadFullFlatBuffers/1000/5000"], BLUE),
    ]
    a_labels = [x[0] for x in alloc_items][::-1]
    a_vals = [x[1] for x in alloc_items][::-1]
    a_colors = [x[2] for x in alloc_items][::-1]
    ay = np.arange(len(a_labels))

    ax2.barh(ay, a_vals, color=a_colors, height=0.64)
    ax2.set_yticks(ay, a_labels)
    ax2.set_xlabel("Heap allocations per op (lower is better)")
    ax2.set_title("Heap allocations per Large operation", loc="left", pad=10)
    ax2.set_xlim(0, max(a_vals) * 1.28)
    ax2.grid(axis="y", visible=False)

    for yi, v in zip(ay, a_vals):
        ax2.text(v + max(a_vals) * 0.02, yi, f"{int(round(v)):,}", va="center", ha="left", fontsize=9, color="#1E293B")

    fig.suptitle(
        "FlatBuffers reads 4–14× faster with zero heap allocations; presized encode ties Protobuf arena",
        x=0.04,
        y=0.95,
        ha="left",
        fontsize=13.5,
        fontweight="bold",
        color="#0F172A",
    )
    fig.text(
        0.04,
        0.885,
        "AWS EC2 c7g.xlarge (Graviton3, GCC 13.3, -O3) · 5 repetitions per case · blue/teal = FlatBuffers, gray = Protobuf",
        ha="left",
        fontsize=9.5,
        color="#475569",
    )

    out_path = RESULTS_DIR / "summary.png"
    fig.savefig(out_path, dpi=300, bbox_inches="tight", facecolor="white", pad_inches=0.2)
    plt.close(fig)


def plot_payload_and_fix(
    after_us: dict[str, float],
    before_us: dict[str, float],
    payload_bytes: dict[str, float],
) -> None:
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11.5, 4.4))
    fig.subplots_adjust(wspace=0.34, top=0.77, bottom=0.16, left=0.08, right=0.96)

    workloads = [("Tiny", "1/0"), ("Small", "10/10"), ("Medium", "100/500"), ("Large", "1000/5000")]
    x = np.arange(len(workloads))
    w = 0.35

    # Panel 1: Payload size ratio (FlatBuffers / Protobuf) with exact byte labels
    pb_bytes = [payload_bytes[f"BM_EncodeProtobuf/{k}"] for _, k in workloads]
    fb_bytes = [payload_bytes[f"BM_EncodeFlatBuffers/{k}"] for _, k in workloads]
    ratios = [fb / pb for fb, pb in zip(fb_bytes, pb_bytes)]

    bars = ax1.bar(x, ratios, width=0.52, color=SLATE)
    ax1.axhline(1.0, color="#94A3B8", linestyle="--", linewidth=1)
    ax1.set_xticks(x, [name for name, _ in workloads])
    ax1.set_ylabel("FlatBuffers / Protobuf size ratio")
    ax1.set_title("Protobuf payloads are 2–3× smaller on the wire", loc="left", pad=10)
    ax1.set_ylim(0, max(ratios) * 1.25)
    ax1.grid(axis="x", visible=False)

    def fmt_bytes(b: float) -> str:
        return f"{b / 1024:.0f} KB" if b >= 10_000 else f"{int(b):,} B"

    for bar, r, pb, fb in zip(bars, ratios, pb_bytes, fb_bytes):
        ax1.text(
            bar.get_x() + bar.get_width() / 2,
            r + 0.08,
            f"{r:.2f}×\n({fmt_bytes(pb)} vs {fmt_bytes(fb)})",
            ha="center",
            va="bottom",
            fontsize=8.5,
            color="#1E293B",
        )

    # Panel 2: Encoder fix speedup (% faster after reusing attribute offset vector)
    fix_workloads = [("Small", "10/10"), ("Medium", "100/500"), ("Large", "1000/5000")]
    fx = np.arange(len(fix_workloads))
    def_pct = [
        (1.0 - after_us[f"BM_EncodeFlatBuffers/{k}"] / before_us[f"BM_EncodeFlatBuffers/{k}"]) * 100
        for _, k in fix_workloads
    ]
    pre_pct = [
        (1.0 - after_us[f"BM_EncodeFlatBuffersPresized/{k}"] / before_us[f"BM_EncodeFlatBuffersPresized/{k}"]) * 100
        for _, k in fix_workloads
    ]

    b1 = ax2.bar(fx - w / 2, def_pct, width=w, color=BLUE, label="Default builder")
    b2 = ax2.bar(fx + w / 2, pre_pct, width=w, color=TEAL, label="Presized builder")
    ax2.set_xticks(fx, [name for name, _ in fix_workloads])
    ax2.set_ylabel("Encode time reduction (%)")
    ax2.set_title("Reusing one vector cuts FlatBuffers encode 8–15%", loc="left", pad=10)
    ax2.set_ylim(0, 19.5)
    ax2.grid(axis="x", visible=False)
    ax2.legend(frameon=False, loc="upper left", fontsize=9.5)

    for bars_group in (b1, b2):
        for bar in bars_group:
            v = bar.get_height()
            ax2.text(
                bar.get_x() + bar.get_width() / 2,
                v + 0.4,
                f"-{v:.1f}%",
                ha="center",
                va="bottom",
                fontsize=9,
                color="#1E293B",
            )

    fig.suptitle(
        "The size trade-off vs. an 8–15% profiling win from cutting 6,005 temporary allocations to 6",
        x=0.04,
        y=0.95,
        ha="left",
        fontsize=13,
        fontweight="bold",
        color="#0F172A",
    )
    fig.text(
        0.04,
        0.875,
        "Left: serialized byte ratio (lower favors FlatBuffers) · Right: encode speedup with byte-identical output",
        ha="left",
        fontsize=9.5,
        color="#475569",
    )

    out_path = RESULTS_DIR / "payload_and_fix.png"
    fig.savefig(out_path, dpi=300, bbox_inches="tight", facecolor="white", pad_inches=0.2)
    plt.close(fig)


def main() -> None:
    after_us, payload_bytes = load_medians(AFTER_JSON)
    before_us, _ = load_medians(BEFORE_JSON)
    allocs = load_allocs(ALLOCS_TXT)
    plot_summary(after_us, allocs)
    plot_payload_and_fix(after_us, before_us, payload_bytes)
    print("Wrote results/summary.png and results/payload_and_fix.png")


if __name__ == "__main__":
    main()
