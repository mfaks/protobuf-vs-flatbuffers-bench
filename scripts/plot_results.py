#!/usr/bin/env python3
"""Generate summary charts from committed benchmark results.

Reads:
  - results/benchmarks-20261128-043626.json (post-fix medians)
  - results/allocs-per-op-20261128-043626.txt (heap allocations per operation)

Writes:
  - results/summary.png (Large-batch latency & heap allocations)
  - results/latency_balls.svg (Animated Large full-read latency race)
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
RESULTS_DIR = REPO_ROOT / "results"

AFTER_JSON = RESULTS_DIR / "benchmarks-20261128-043626.json"
ALLOCS_TXT = RESULTS_DIR / "allocs-per-op-20261128-043626.txt"

BLUE = "#2563EB"       # FlatBuffers default
TEAL = "#0F766E"       # FlatBuffers secondary (presized / verified)
SLATE = "#94A3B8"      # Protobuf default
DARK_SLATE = "#475569" # Protobuf arena


def _configure_matplotlib():
    import matplotlib.pyplot as plt
    import numpy as np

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
    return plt, np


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
    plt, np = _configure_matplotlib()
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


def write_latency_balls_svg(cpu_us: dict[str, float], allocs: dict[str, float]) -> None:
    """Generate a clean, executive-friendly CSS-animated SVG comparing Large full-read latencies."""
    _ = allocs
    rows = [
        (
            "fb-trusted",
            "FlatBuffers (trusted)",
            cpu_us["BM_ReadFullFlatBuffers/1000/5000"],
            BLUE,
            "#DBEAFE",
        ),
        (
            "fb-verify",
            "FlatBuffers (untrusted)",
            cpu_us["BM_VerifyAndReadFullFlatBuffers/1000/5000"],
            TEAL,
            "#CCFBF1",
        ),
        (
            "pb-arena",
            "Protobuf (arena)",
            cpu_us["BM_ParseAndReadFullProtobufArena/1000/5000"],
            DARK_SLATE,
            "#E2E8F0",
        ),
        (
            "pb-default",
            "Protobuf (default)",
            cpu_us["BM_ParseAndReadFullProtobuf/1000/5000"],
            SLATE,
            "#F1F5F9",
        ),
    ]

    slowest_us = max(r[2] for r in rows)
    slowest_duration_s = 6.0

    width = 760
    height = 258
    track_x = 200
    track_w = 368
    track_h = 24
    ball_r = 8.5
    pad_x = 12
    travel_px = track_w - (2 * pad_x)
    start_cx = track_x + pad_x

    css_rules: list[str] = [
        f"@keyframes bounce {{ from {{ transform: translateX(0px); }} to {{ transform: translateX({travel_px}px); }} }}",
        ".ball { animation-name: bounce; animation-timing-function: linear; animation-iteration-count: infinite; animation-direction: alternate; }",
    ]
    for slug, _, us, _, _ in rows:
        dur = (us / slowest_us) * slowest_duration_s
        css_rules.append(f".{slug} {{ animation-duration: {dur:.3f}s; }}")

    row_elements: list[str] = []
    start_y = 82
    row_step = 42
    for idx, (slug, label, us, color, pill_bg) in enumerate(rows):
        y = start_y + idx * row_step
        cy = y + track_h / 2
        speedup = slowest_us / us
        us_str = f"{us:,.0f} µs"
        ratio_str = f"{round(speedup)}× faster" if speedup >= 1.5 else "baseline"

        badge_color = "#64748B" if color == SLATE else color
        row_elements.append(
            f"""  <g>
    <text x="24" y="{y + 16}" class="row-label">{label}</text>
    <rect x="{track_x}" y="{y}" width="{track_w}" height="{track_h}" rx="12" fill="#F8FAFC" stroke="#E2E8F0" stroke-width="1" />
    <circle class="ball {slug}" cx="{start_cx}" cy="{cy:.1f}" r="{ball_r}" fill="{color}" />
    <text x="648" y="{y + 16}" text-anchor="end" class="metric">{us_str}</text>
    <rect x="660" y="{y + 2}" width="76" height="20" rx="10" fill="{pill_bg}" />
    <text x="698" y="{y + 15.5}" text-anchor="middle" class="badge" fill="{badge_color}">{ratio_str}</text>
  </g>"""
        )

    svg = f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" width="{width}" height="{height}" role="img" aria-labelledby="title desc">
  <title id="title">FlatBuffers reads 6,000 records up to 14x faster than Protobuf</title>
  <desc id="desc">Animated read-latency comparison for 6,000 records: FlatBuffers trusted (155 us), FlatBuffers verified (272 us), Protobuf arena (1,115 us), and Protobuf default (2,189 us).</desc>
  <style>
    text {{ font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Inter, Helvetica, Arial, sans-serif; }}
    .title {{ font-size: 16px; font-weight: 700; fill: #0F172A; }}
    .subtitle {{ font-size: 12px; fill: #64748B; }}
    .row-label {{ font-size: 13px; font-weight: 600; fill: #0F172A; }}
    .metric {{ font-size: 13px; font-weight: 700; fill: #0F172A; font-variant-numeric: tabular-nums; }}
    .badge {{ font-size: 11px; font-weight: 700; font-variant-numeric: tabular-nums; }}
    {"\n    ".join(css_rules)}
  </style>
  <rect x="0.75" y="0.75" width="{width - 1.5}" height="{height - 1.5}" rx="12" fill="#FFFFFF" stroke="#E2E8F0" stroke-width="1.5" />
  <text x="24" y="34" class="title">FlatBuffers reads 6,000 records up to 14× faster than Protobuf</text>
  <text x="24" y="54" class="subtitle">Each bounce is one full read · faster ball means lower latency</text>
{chr(10).join(row_elements)}
</svg>
"""
    (RESULTS_DIR / "latency_balls.svg").write_text(svg, encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--svg-only", action="store_true", help="Only regenerate results/latency_balls.svg")
    args = parser.parse_args()

    after_us, _ = load_medians(AFTER_JSON)
    allocs = load_allocs(ALLOCS_TXT)
    write_latency_balls_svg(after_us, allocs)
    if args.svg_only:
        print("Wrote results/latency_balls.svg")
        return

    plot_summary(after_us, allocs)
    print("Wrote results/summary.png and results/latency_balls.svg")


if __name__ == "__main__":
    main()
