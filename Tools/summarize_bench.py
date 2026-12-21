#!/usr/bin/env python3
import json
import sys


def main(argv):
    if len(argv) < 2:
        print("usage: summarize_bench.py result.json [more.json ...]")
        return 2
    for path in argv[1:]:
        with open(path, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        summary = data.get("summary", {})
        print(
            f"MODE {data.get('mode', '?')} trials={data.get('trials', '?')} "
            f"cases={summary.get('cases', 0)} wins={summary.get('wins', 0)} "
            f"geomean={summary.get('geomean_speedup', 0):.3f} "
            f"mean={summary.get('arithmetic_speedup', 0):.3f} "
            f"min={summary.get('min_speedup', 0):.3f} "
            f"max={summary.get('max_speedup', 0):.3f}"
        )
        for entry in data.get("cases", []):
            tail = ""
            if "ftl_tail" in entry:
                tail = (
                    f" tail_ftl p50={entry['ftl_tail']['p50']:.1f}"
                    f" p99={entry['ftl_tail']['p99']:.1f}"
                    f" p99.9={entry['ftl_tail']['p99_9']:.1f}"
                    f" max={entry['ftl_tail']['max']:.1f}"
                    f" | tail_stl p50={entry['stl_tail']['p50']:.1f}"
                    f" p99={entry['stl_tail']['p99']:.1f}"
                    f" p99.9={entry['stl_tail']['p99_9']:.1f}"
                    f" max={entry['stl_tail']['max']:.1f}"
                )
            print(
                f"  {entry['case']}: ftl={entry['ftl']['median']:.3f} "
                f"stl={entry['stl']['median']:.3f} x{entry['speedup']:.3f}"
                f" ftl_p99.9={entry['ftl']['p99_9']:.3f} "
                f"stl_p99.9={entry['stl']['p99_9']:.3f}{tail}"
            )
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
