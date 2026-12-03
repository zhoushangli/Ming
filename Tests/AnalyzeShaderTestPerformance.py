import argparse
import bisect
import collections
import csv
import json
import math
import statistics
from pathlib import Path


SCENARIOS = {"0": "idle", "1": "translate", "2": "rotate", "3": "manual"}
STAGES = ["begin_ms", "update_ms", "render_ms", "end_ms", "scene_ms", "gizmos_ms", "render_server_ms", "present_ms"]
DETAIL_STAGES = ["canvas_prepare_ms", "viewport_render_ms", "graph_execute_ms", "node_process_ms", "layout_ms"]


def percentile(values, fraction):
    values = sorted(values)
    index = (len(values) - 1) * fraction
    low, high = math.floor(index), math.ceil(index)
    return values[low] + (values[high] - values[low]) * (index - low)


def analyze(directory):
    with (directory / "frames.csv").open() as file:
        rows = list(csv.DictReader(file))
    rows = [row for row in rows if row.get("minimized", "0") != "1"]
    groups = collections.defaultdict(list)
    for row in rows:
        groups[(row["repeat"], row["scenario"], row["focused"])].append(row)
    result = {}
    for (repeat, scenario, focused), frames in groups.items():
        frames = frames[1:]
        if not frames:
            continue
        values = [float(frame["interval_ms"]) for frame in frames]
        entry = {
            "frames": len(frames),
            "median_ms": statistics.median(values),
            "p95_ms": percentile(values, 0.95),
            "p99_ms": percentile(values, 0.99),
            "over_33_3_percent": 100 * sum(v > 33.3 for v in values) / len(values),
            "over_50_percent": 100 * sum(v > 50 for v in values) / len(values),
            "focused_percent": 100 * sum(f["focused"] == "1" for f in frames) / len(frames),
            "stages_mean_ms": {key: statistics.mean(float(f[key]) for f in frames) for key in STAGES + DETAIL_STAGES if key in frames[0]},
            "clock_and_uninstrumented_mean_ms": statistics.mean(float(f["frame_ms"]) - sum(float(f[key]) for key in STAGES[:4]) for f in frames),
            "position_range": {key: max(float(f[key]) for f in frames) - min(float(f[key]) for f in frames) for key in ("x", "y", "z", "yaw", "pitch")},
        }
        result[f"{SCENARIOS[scenario]}_{int(repeat) + 1}_{'focused' if focused == '1' else 'unfocused'}"] = entry
    samples_path = directory / "samples.csv"
    if samples_path.exists():
        with samples_path.open() as file:
            samples = list(csv.DictReader(file))
        frame_starts = [float(row["qpc_seconds"]) for row in rows]
        def in_recorded_frame(sample):
            time = float(sample["qpc_seconds"])
            index = bisect.bisect_right(frame_starts, time) - 1
            return index >= 0 and time <= frame_starts[index] + float(rows[index]["frame_ms"]) / 1000
        samples = [s for s in samples if in_recorded_frame(s)]
        leaf = collections.Counter()
        inclusive = collections.Counter()
        for sample in samples:
            stack = sample["stack"].strip(";").split(";")
            leaf.update(stack[:1])
            inclusive.update(set(stack))
        result["sampling"] = {
            "samples": len(samples),
            "suspended_mean_ms": statistics.mean(float(s["suspended_ms"]) for s in samples) if samples else None,
            "suspended_total_ms": sum(float(s["suspended_ms"]) for s in samples),
            "wall_clock_leaf": leaf.most_common(30),
            "wall_clock_inclusive": inclusive.most_common(50),
        }
    return result, rows


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    args = parser.parse_args()
    all_results = {}
    plot_rows = {}
    for frames in sorted(args.root.glob("*/*/frames.csv")):
        directory = frames.parent
        if "smoke" in directory.name or directory.name == "pilot_flags" or directory.name.startswith("timeout_check"):
            continue
        key = str(directory.relative_to(args.root))
        results, rows = analyze(directory)
        all_results[key], plot_rows[key] = results, rows
    (args.root / "summary.json").write_text(json.dumps(all_results, indent=2), encoding="utf-8")
    lines = ["Focus states are grouped separately; minimized frames and each group's first interval are excluded.",
             "Legacy captures have no run.json provenance. Partial captures are diagnostic only. Sampled timings are not baselines.", "",
             "| Run | Evidence | Scenario/repeat/focus | Frames | Median ms | P95 ms | P99 ms | >33.3 ms % | >50 ms % | Focus % |",
             "| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"]
    for run, results in all_results.items():
        directory = args.root / run
        evidence = "legacy-unverified"
        if (directory / "run.json").exists():
            manifest = json.loads((directory / "run.json").read_text(encoding="utf-8-sig"))
            evidence = "sampled" if manifest["sampled"] else "baseline"
            if not (directory / "complete.txt").exists():
                evidence += "/partial"
        for name, data in results.items():
            if name == "sampling":
                continue
            lines.append(f"| {run} | {evidence} | {name} | {data['frames']} | {data['median_ms']:.2f} | {data['p95_ms']:.2f} | {data['p99_ms']:.2f} | {data['over_33_3_percent']:.1f} | {data['over_50_percent']:.1f} | {data['focused_percent']:.1f} |")
    (args.root / "summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    baseline = {key: rows for key, rows in plot_rows.items()
                if Path(key).name == "background_v2"
                and (args.root / key / "complete.txt").exists()
                and Path(key).parent.name in {"Debug_Baseline", "Release_Baseline"}}
    if baseline:
        figure, axes = plt.subplots(3, 1, figsize=(11, 8), sharex=True)
        for key, rows in baseline.items():
            for scenario in ("0", "1", "2"):
                frames = [r for r in rows if r["scenario"] == scenario and r["repeat"] == "0" and r.get("minimized", "0") == "0"][1:]
                if not frames:
                    continue
                start = float(frames[0]["qpc_seconds"])
                axes[int(scenario)].plot([float(r["qpc_seconds"]) - start for r in frames],
                    [float(r["interval_ms"]) for r in frames], label=key.split("_")[0], linewidth=0.7, alpha=0.8)
                axes[int(scenario)].set_title(SCENARIOS[scenario])
                axes[int(scenario)].set_ylabel("App frame interval (ms)")
                axes[int(scenario)].grid(alpha=0.2)
        axes[0].legend()
        axes[-1].set_xlabel("Seconds in scenario (first repeat)")
        figure.tight_layout()
        figure.savefig(args.root / "frame_intervals.png", dpi=150)
        plt.close(figure)
    print("\n".join(lines))


if __name__ == "__main__":
    main()
