"""Chttp-web arena, adapted for Ultrantor CI. See LICENSE."""
import json
import os
import re
import subprocess
import time
from pathlib import Path
from urllib.request import urlopen

CPUS = os.cpu_count() or 4
CONNS = 256
DURATION = "5s"
WRK_THREADS = 2

TARGETS = [
    ("Chttp-web (C++20)",  "build-chttp/bench_chttp",          18080),
    ("ultrantor (C++20)",  "build-ultrantor/ultrantor_bench",  18081),
]

def read_rss_kb(pid):
    try:
        with open(f"/proc/{pid}/status") as f:
            for line in f:
                if line.startswith("VmRSS:"):
                    return int(line.split()[1])
    except Exception:
        pass
    raise RuntimeError(f"Missing RSS for PID {pid}")

def parse_latency_us(s):
    if not s:
        return float("inf")
    m = re.match(r"([0-9.]+)\s*(us|ms|s)", s)
    if not m:
        return float("inf")
    val = float(m.group(1))
    unit = m.group(2)
    if unit == "ms":
        return val * 1000.0
    if unit == "s":
        return val * 1_000_000.0
    return val

def run_wrk_with_peak(url, pid, lua=None):
    cmd = ["wrk", f"-t{WRK_THREADS}", f"-c{CONNS}", f"-d{DURATION}", "--latency"]
    if lua:
        cmd += ["-s", lua]
    cmd.append(url)
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    peak = read_rss_kb(pid)
    while proc.poll() is None:
        r = read_rss_kb(pid)
        if r > peak:
            peak = r
        time.sleep(0.05)
    out = proc.stdout.read()
    print(out, flush=True)
    rps_m = re.search(r"Requests/sec:\s*([0-9.]+)", out)
    lat_m = re.search(r"^\s*Latency\s+(\S+)", out, re.MULTILINE)
    p99_m = re.search(r"^\s*99%\s+(\S+)", out, re.MULTILINE)
    if (proc.returncode or not rps_m or float(rps_m.group(1)) <= 0
            or not lat_m or not p99_m or "Non-2xx or 3xx responses:" in out
            or "Socket errors:" in out):
        raise RuntimeError(f"Invalid wrk sample for {url}")
    return (
        float(rps_m.group(1)) if rps_m else 0.0,
        lat_m.group(1) if lat_m else "n/a",
        p99_m.group(1) if p99_m else "n/a",
        peak,
    )

results = []
for name, binary, port in TARGETS:
    print(f"\n================ {name} (:{port}) ================", flush=True)
    env = os.environ.copy()
    env["PORT"] = str(port)
    env["THREADS"] = str(CPUS)
    srv = subprocess.Popen([binary], env=env)
    try:
        base = f"http://127.0.0.1:{port}"
        for attempt in range(50):
            if srv.poll() is not None:
                raise RuntimeError(f"{name} exited before benchmark")
            try:
                with urlopen(base + "/plaintext", timeout=1) as response:
                    payload = response.read()
                break
            except OSError:
                time.sleep(0.1)
        else:
            raise RuntimeError(f"{name} never became ready")
        if response.status != 200 or payload != b"Hello, World!":
            raise RuntimeError(f"{name} returned unexpected plaintext")
        with urlopen(base + "/json", timeout=2) as response:
            if response.status != 200 or json.load(response) != {"message": "Hello, World!"}:
                raise RuntimeError(f"{name} returned unexpected JSON")
        time.sleep(0.8)
        idle_kb = read_rss_kb(srv.pid)
        pt_rps, pt_lat, pt_p99, p1 = run_wrk_with_peak(base + "/plaintext", srv.pid)
        pipe_rps, _, _, p2 = run_wrk_with_peak(
            base + "/plaintext", srv.pid, str(Path(__file__).with_name("pipeline16.lua")))
        js_rps, js_lat, js_p99, p3 = run_wrk_with_peak(base + "/json", srv.pid)
        peak_kb = max(idle_kb, p1, p2, p3)
        if srv.poll() is not None:
            raise RuntimeError(f"{name} exited during benchmark")
    finally:
        srv.terminate()
        try:
            srv.wait(timeout=3)
        except subprocess.TimeoutExpired:
            srv.kill()
            srv.wait()
    time.sleep(0.5)

    results.append({
        "name": name,
        "pt_rps": pt_rps,
        "pt_lat": pt_lat,
        "pt_lat_us": parse_latency_us(pt_lat),
        "pt_p99": pt_p99,
        "pipe_rps": pipe_rps,
        "js_rps": js_rps,
        "js_lat": js_lat,
        "js_p99": js_p99,
        "idle_mb": idle_kb / 1024.0,
        "peak_mb": peak_kb / 1024.0,
    })

def medal_map(key, reverse=True):
    medals = ["🥇", "🥈"]
    ordered = sorted(results, key=lambda r: r[key], reverse=reverse)
    return {r["name"]: medals[i] for i, r in enumerate(ordered[:2])}

m_pt_rps = medal_map("pt_rps", True)
m_pt_lat = medal_map("pt_lat_us", False)
m_pipe   = medal_map("pipe_rps", True)
m_js_rps = medal_map("js_rps", True)
m_idle   = medal_map("idle_mb", False)
m_peak   = medal_map("peak_mb", False)

cpu_model = "unknown"
try:
    with open("/proc/cpuinfo") as f:
        for line in f:
            if line.startswith("model name"):
                cpu_model = line.split(":", 1)[1].strip()
                break
except Exception:
    pass

lines = [
    "## HTTP Framework Benchmark Arena (Linux)",
    "",
    f"- **Host CPUs:** `{CPUS}` cores (`{cpu_model}`)",
    f"- **Config:** `THREADS={CPUS}`, `CONNS={CONNS}`, `DURATION={DURATION}`, `WRK_THREADS={WRK_THREADS}`",
    f"- **ultrantor rev:** `{subprocess.check_output(['git', '-C', 'ultrantor', 'rev-parse', '--short', 'HEAD'], text=True).strip()}`",
    f"- **Chttp-web rev:** `{subprocess.check_output(['git', '-C', 'Chttp-web', 'rev-parse', '--short', 'HEAD'], text=True).strip()}`",
    "- **Mode:** HTTP/1.1, TLS off, JSON serialized per request. RSS sampled every 50 ms.",
    "- **Pipelining:** 16 requests/batch via `wrk` Lua script",
    "",
    "| Framework | Plaintext RPS | Plaintext Avg Latency | Plaintext P99 | Pipelined x16 RPS | JSON RPS | Idle RSS | Sampled Peak RSS |",
    "|---|---:|---:|---:|---:|---:|---:|---:|",
]
for r in results:
    n = r["name"]
    lines.append(
        f"| **{n}** "
        f"| {m_pt_rps.get(n, '')} {r['pt_rps']:.2f} "
        f"| {m_pt_lat.get(n, '')} {r['pt_lat']} "
        f"| {r['pt_p99']} "
        f"| {m_pipe.get(n, '')} {r['pipe_rps']:.2f} "
        f"| {m_js_rps.get(n, '')} {r['js_rps']:.2f} "
        f"| {m_idle.get(n, '')} {r['idle_mb']:.2f} MB "
        f"| {m_peak.get(n, '')} {r['peak_mb']:.2f} MB |"
    )

summary = "\n".join(lines) + "\n"
Path("arena.json").write_text(json.dumps({"config": lines[2:8], "results": results}, indent=2, allow_nan=False))
Path("arena.md").write_text(summary, encoding="utf-8")
print("\n" + summary, flush=True)
sp = os.environ.get("GITHUB_STEP_SUMMARY")
if sp:
    with open(sp, "a") as f:
        f.write(summary)
