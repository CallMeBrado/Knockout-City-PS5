#!/usr/bin/env python3
"""Builds the stand-in driver and the pacing test with Visual Studio, and runs the cases (about 40 s)."""
import os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
HERE = Path(__file__).resolve().parent; OUT = HERE.parent.parent / "out" / "layer-test"; OUT.mkdir(parents=True, exist_ok=True)
vs = subprocess.run([r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe", "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"], capture_output=True, text=True).stdout.strip()
(OUT / "build.cmd").write_text(f'''@call "{vs}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul
@cl /nologo /W0 /O2 /I"{HERE}\\include" /LD "{HERE}\\mock-driver.c" /Fe:winevulkan.dll /link /nologo || exit /b 1
@cl /nologo /W0 /O2 /I"{HERE}\\include" "{HERE}\\pace-test.c" winmm.lib /Fe:pace-test.exe /link /nologo || exit /b 1
@if exist "{HERE}\\gpu-test.c" cl /nologo /W3 /O2 /I"{HERE}\\include" "{HERE}\\gpu-test.c" user32.lib /Fe:gpu-test.exe /link /nologo || exit /b 1
''')
built = subprocess.run(["cmd", "/c", str(OUT / "build.cmd")], cwd=OUT, capture_output=True, text=True)
if built.returncode: sys.exit(built.stdout + built.stderr)
(OUT / "vulkan-1.dll").write_bytes((HERE.parent.parent / "out" / "layer" / "vulkan-1.dll").read_bytes())
# name, screen Hz, images, game's work ms, GPU ms, extra, environment, check(fps, delay, delay with pacing off)
CASES = [
    ("60 Hz, 3 images", 60, 3, 4.5, 5, "", {}, lambda f, d, o: f > 59.3 and d < 18.5 and d < o - 20),
    ("60 Hz, 5 images", 60, 5, 4.5, 5, "", {}, lambda f, d, o: f > 59.3 and d < 18.5 and d < o - 50),
    ("60 Hz, heavy: 9 + 10 ms", 60, 3, 9, 10, "", {}, lambda f, d, o: f > 56 and d < o + 1),
    ("120 Hz, light", 120, 3, 3, 3, "", {}, lambda f, d, o: f > 117 and d < 10.5),
    ("120 Hz, 5 + 6 ms", 120, 3, 5, 6, "", {}, lambda f, d, o: f > 105 and d < o + 1),
    ("60 Hz, new swapchain", 60, 3, 4.5, 5, "recreate", {}, lambda f, d, o: f > 59.3 and d < 18.5),
    ("60 Hz, game holds two", 60, 4, 4.5, 5, "double", {}, lambda f, d, o: f > 59 and d < o),
    ("60 Hz, with counter", 60, 3, 4.5, 5, "", {"DXVK_HUD": "fps"}, lambda f, d, o: f > 59.3 and d < 18.5),
]
def run(case, pace):
    name, hz, images, cpu, gpu, extra, more, _ = case
    env = dict(os.environ, MOCK_HZ=str(hz), MOCK_IMAGES=str(images), MOCK_GPU_US=str(int(gpu * 1000)), PW_KOC_PACE=pace, PW_KOC_WARMUP="60", **more)
    r = subprocess.run([str(OUT / "pace-test.exe"), str(int(cpu * 1000)), "18", *([extra] if extra else [])], cwd=OUT, env=env, capture_output=True, text=True, timeout=60)
    m = re.search(r"RESULT fps=([\d.]+) delay_ms=([\d.]+) misuse=(\d+)", r.stdout)
    return (float(m[1]), float(m[2]), int(m[3]), r.stdout) if m else (0, 0, 1, r.stdout + r.stderr + f" exit {r.returncode}")
bad = 0
if (HERE / "gpu-test.c").is_file():                      # the counter, on this PC's own graphics card
    gpu = OUT / "gpu"; gpu.mkdir(exist_ok=True)
    for source, target in ((OUT / "vulkan-1.dll", "vulkan-1.dll"), (Path(r"C:\Windows\System32\vulkan-1.dll"), "winevulkan.dll"), (OUT / "gpu-test.exe", "gpu-test.exe")):
        (gpu / target).write_bytes(source.read_bytes())
    for height in ("1080", "1440", "2160"):
        r = subprocess.run([str(gpu / "gpu-test.exe"), height], cwd=gpu, env=dict(os.environ, DXVK_HUD="fps", PW_KOC_WARMUP="60"), capture_output=True, text=True, timeout=60)
        bad += r.returncode != 0; (gpu / "counter.bmp").replace(gpu / f"counter-{height}.bmp")
        print(("ok  " if not r.returncode else "FAIL") + f" counter on the real GPU at {height}\n      " + (r.stdout + r.stderr).strip().replace("\n", "\n      "))
if "--gpu" in sys.argv: sys.exit(bad and "failed")
with ThreadPoolExecutor(6) as pool:
    jobs = [(c, pool.submit(run, c, "0"), pool.submit(run, c, "1")) for c in CASES]
    for case, off, on in jobs:
        off, on = off.result(), on.result()
        ok = case[7](on[0], on[1], off[1]) and not on[2] and not off[2]; bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {case[0]:26s} without: {off[0]:5.1f} fps {off[1]:5.1f} ms   with: {on[0]:5.1f} fps {on[1]:5.1f} ms   misuse {off[2]}/{on[2]}")
        if not ok or "-v" in sys.argv: print("      " + on[3].strip().replace("\n", "\n      "))
sys.exit(bad and f"{bad} failed")
