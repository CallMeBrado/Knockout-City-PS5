#!/usr/bin/env python3
"""Says how smoothly the game ran and what its frames waited for, from a session log made with the
measuring lines in title/knockout-city.profile.

  python frame-report.py            the newest log in logs/logs
  python frame-report.py FILE
"""
import re, sys
from collections import defaultdict
from pathlib import Path

LOGS = Path(__file__).resolve().parent / "logs" / "logs"
PRESENT = re.compile(r"PW_VK_RADV_PRESENT version=1 frame=(\d+) thread=(\d+) tsc=(\d+) interval=(\d+) ticks=(\d+) result=(-?\d+)")
THREAD = re.compile(r"PW_VK_RADV_PROFILE version=1 frame=(\d+) frames=(\d+) thread=(\d+) tsc=\d+ wall=(\d+) calls=\d+ ticks=\d+([^\n]*)")
CALL = re.compile(r"(vk\w+|other)=(\d+)/(\d+)")


def percentile(values, part):
    values = sorted(values)
    return values[min(len(values) - 1, int(len(values) * part))] if values else 0.0


def report(text):
    hz = re.search(r"PW_VK_RADV_PROFILE version=1 start tsc_hz=(\d+)", text)
    frames = [tuple(map(int, m.groups())) for m in PRESENT.finditer(text)]
    if not frames:
        return ["No frame lines in this log."]
    # The start line may have rotated away; the console's clock is the same every time.
    hz = int(hz.group(1)) if hz else 1_596_300_000
    ms = 1000 / hz
    first = frames[0][2]
    out, blocks = [], defaultdict(list)
    for _, _, tsc, interval, ticks, _ in frames[1:]:
        blocks[int((tsc - first) * ms / 10000)].append((interval * ms, ticks * ms))
    out.append(f"{len(frames)} frames, {(frames[-1][2] - first) * ms / 1000:.0f} s, tsc_hz={hz}")
    out.append("   from     fps   frame ms: middle / slow 1 in 20 / slowest")
    for block, rows in sorted(blocks.items()):
        times = [r[0] for r in rows]
        out.append(f"  {block * 10:4d} s  {1000 * len(times) / sum(times):6.1f}   {percentile(times, .5):6.1f} / {percentile(times, .95):6.1f} / {max(times):6.1f}")
    # Per thread: the calls it spent its time in, a frame, over the last half of the run (after loading).
    middle = frames[len(frames) // 2][0]
    calls, counted, wall = defaultdict(lambda: defaultdict(lambda: [0, 0])), defaultdict(int), defaultdict(int)
    for m in THREAD.finditer(text):
        frame, n, thread = int(m[1]), int(m[2]), int(m[3])
        if frame < middle:
            continue
        counted[thread] += n; wall[thread] += int(m[4])
        for name, count, ticks in CALL.findall(m[5]):
            calls[thread][name][0] += int(count); calls[thread][name][1] += int(ticks)
    out.append("In the second half, ms a frame inside the graphics driver:")
    busiest = sorted(calls, key=lambda t: -sum(v[1] for v in calls[t].values()))[:6]
    for thread in busiest:
        n = max(counted[thread], 1)
        top = sorted(calls[thread].items(), key=lambda kv: -kv[1][1])[:5]
        out.append(f"  thread {thread:3d}: " + ", ".join(f"{k} {v[1] * ms / n:.2f} ({v[0] / n:.1f}x)" for k, v in top))
    slow = re.findall(r"PW_VK_RADV_EVENT version=1 frame=\d+ thread=\d+ tsc=\d+ fn=(\w+) ticks=(\d+)", text)
    kinds = defaultdict(list)
    for name, ticks in slow:
        kinds[name].append(int(ticks) * ms)
    out.append("Driver calls over the limit: " + (", ".join(f"{k} {len(v)}x, longest {max(v):.0f} ms" for k, v in sorted(kinds.items(), key=lambda kv: -len(kv[1]))) or "none"))
    wine = [float(v) for v in re.findall(r"trace:fps:\S+ \S+ @ approx ([0-9.]+)fps", text)]
    if wine:
        out.append(f"Wine's own count: {len(wine)} readings, middle {percentile(wine, .5):.1f} fps, lowest {min(wine):.1f}")
    return out


def self_check():
    hz, lines, tsc = 1_000_000_000, ["PW_VK_RADV_PROFILE version=1 start tsc_hz=1000000000 event_us=50000 functions=173 enabled_by=env"], 5
    for frame in range(1, 1201):
        interval = 16_666_667 if frame <= 600 else 40_000_000
        tsc += interval
        lines.append(f"PW_VK_RADV_PRESENT version=1 frame={frame} thread=2 tsc={tsc} interval={interval} ticks=500 result=0")
        lines.append(f"PW_VK_RADV_PROFILE version=1 frame={frame} frames=1 thread=2 tsc={tsc} wall={interval} calls=2 ticks=9 vkWaitForFences=1/20000000 vkQueuePresentKHR=1/500")
    got = "\n".join(report("\n".join(lines)))
    assert "     0 s    60.0     16.7 /   16.7" in got and "    20 s    25.0     40.0 /   40.0" in got, got
    assert "vkWaitForFences 20.00 (1.0x)" in got, got


self_check()
if len(sys.argv) > 1:
    path = Path(sys.argv[1])
else:
    path = max(LOGS.glob("session-*.log"), key=lambda p: p.stat().st_mtime)
previous = path.with_name(path.stem + ".previous.log")
text = (previous.read_text(encoding="utf-8", errors="replace") if previous.is_file() else "") + path.read_text(encoding="utf-8", errors="replace")
print(path.name); print("\n".join(report(text)))
