#!/usr/bin/env python3
import csv
import hashlib
import json
import math
import re
import statistics
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path("/home/proje/Projects/Isletim-Proje-R3")
OUT = ROOT / "results" / "r6"
RAW = OUT / "raw"
CHARTS = OUT / "charts"
CHARTS.mkdir(parents=True, exist_ok=True)

SCENARIOS = ["D1", "D2", "D3", "D4", "D5"]
RUNS = [1, 2, 3]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_meta(path: Path) -> dict:
    d = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def parse_log(path: Path) -> tuple[dict, list[dict]]:
    text = path.read_text(encoding="utf-8", errors="replace")
    kv = {}
    threads = []
    m_za = re.search(r"Kilitlenme \(zaman asimi\)\s*:\s*(\d+)\s+kez", text)
    if not m_za:
        raise ValueError(f"Missing zaman asimi in {path}")
    kv["kilit_zaman_asimi"] = int(m_za.group(1))

    for line in text.splitlines():
        line = line.strip()
        if line.startswith("thread="):
            m = re.match(r"thread=(\S+)\s+bloke_ms=([0-9.eE+-]+)\s+bekleme_sayisi=(\d+)", line)
            if m:
                threads.append({
                    "thread_id": m.group(1),
                    "bloke_ms": float(m.group(2)),
                    "bekleme_sayisi": int(m.group(3)),
                })
        elif "=" in line and not line.startswith("===") and not line.startswith("ID"):
            k, v = line.split("=", 1)
            if re.fullmatch(r"[a-z_]+", k):
                kv[k] = v
    return kv, threads


rows = []
thread_rows = []
manifest_runs = []

for sc in SCENARIOS:
    for r in RUNS:
        log_path = RAW / f"{sc}_run{r}.log"
        meta_path = RAW / f"{sc}_run{r}.meta"
        meta = parse_meta(meta_path)
        kv, threads = parse_log(log_path)

        exit_code = int(meta["exit_code"])
        sure_sn = float(kv["sure_sn"])
        ilk_uretim = int(kv["ilk_uretim"])
        ara_uretim = int(kv["ara_uretim"])
        nihai_tuketim = int(kv["nihai_tuketim"])
        ara_tuketim = int(kv["ara_tuketim"])
        throughput = float(kv["throughput_oge_sn"])
        bekleme_sayisi = int(kv["bekleme_sayisi"])
        ort_bekleme_ms = float(kv["ortalama_bekleme_ms"])
        toplam_bloke_ms = float(kv["toplam_bloke_ms"])
        mutex_bekleme_ms = float(kv["mutex_bekleme_ms"])
        kosul_bekleme_ms = float(kv["kosul_bekleme_ms"])
        hesaplama_uyku_ms = float(kv["hesaplama_uyku_ms"])
        bloke_olay_sayisi = int(kv["bloke_olay_sayisi"])
        cekisme_olay_sayisi = int(kv["cekisme_olay_sayisi"])
        deadlock_sayisi = int(kv["deadlock_sayisi"])
        deadlock_sikligi = float(kv["deadlock_sikligi_sn"])
        kilit_zaman_asimi = int(kv["kilit_zaman_asimi"])
        cpu_yuzde = float(kv["cpu_yuzde"])
        tamponda_kalan = int(kv["tamponda_kalan"])
        yarim_aktarim = int(kv["yarim_aktarim"])
        oge_korunumu_str = kv["oge_korunumu"]

        calc_yarim = ara_tuketim - ara_uretim
        calc_korunum = (
            calc_yarim >= 0
            and calc_yarim == yarim_aktarim
            and ilk_uretim == nihai_tuketim + tamponda_kalan + yarim_aktarim
        )
        assert exit_code == 0, f"{sc}_run{r} failed"
        assert oge_korunumu_str == "TUTARLI" and calc_korunum, f"Conservation failed in {sc}_run{r}"
        assert abs(toplam_bloke_ms - (mutex_bekleme_ms + kosul_bekleme_ms)) < 0.01, (
            f"Bloke sum mismatch in {sc}_run{r}: {toplam_bloke_ms} vs {mutex_bekleme_ms}+{kosul_bekleme_ms}"
        )

        tc = len(threads)
        row = {
            "scenario": sc,
            "run": r,
            "exit_code": exit_code,
            "thread_sayisi": tc,
            "sure_sn": f"{sure_sn:.6f}",
            "ilk_uretim": ilk_uretim,
            "ara_uretim": ara_uretim,
            "nihai_tuketim": nihai_tuketim,
            "ara_tuketim": ara_tuketim,
            "throughput_oge_sn": f"{throughput:.6f}",
            "bekleme_sayisi": bekleme_sayisi,
            "ortalama_bekleme_ms": f"{ort_bekleme_ms:.6f}",
            "toplam_bloke_ms": f"{toplam_bloke_ms:.6f}",
            "mutex_bekleme_ms": f"{mutex_bekleme_ms:.6f}",
            "kosul_bekleme_ms": f"{kosul_bekleme_ms:.6f}",
            "hesaplama_uyku_ms": f"{hesaplama_uyku_ms:.6f}",
            "thread_ort_bloke_ms": f"{(toplam_bloke_ms / tc if tc else 0.0):.6f}",
            "thread_maks_bloke_ms": f"{max((t['bloke_ms'] for t in threads), default=0.0):.6f}",
            "bloke_olay_sayisi": bloke_olay_sayisi,
            "cekisme_olay_sayisi": cekisme_olay_sayisi,
            "deadlock_sayisi": deadlock_sayisi,
            "deadlock_sikligi_sn": f"{deadlock_sikligi:.6f}",
            "kilit_zaman_asimi": kilit_zaman_asimi,
            "cpu_yuzde": f"{cpu_yuzde:.6f}",
            "tamponda_kalan": tamponda_kalan,
            "yarim_aktarim": yarim_aktarim,
            "oge_korunumu": oge_korunumu_str,
        }
        rows.append(row)

        for t in threads:
            thread_rows.append({
                "scenario": sc,
                "run": r,
                "thread_id": t["thread_id"],
                "bloke_ms": f"{t['bloke_ms']:.6f}",
                "bekleme_sayisi": t["bekleme_sayisi"],
            })

        manifest_runs.append({
            "scenario": sc,
            "run": r,
            "config": f"configs/{sc}.cfg",
            "raw_log": f"results/r6/raw/{sc}_run{r}.log",
            "raw_log_sha256": sha256_file(log_path),
            "start_utc": meta.get("start_utc"),
            "end_utc": meta.get("end_utc"),
            "exit_code": exit_code,
            "valid": True,
            "conservation_verified": calc_korunum,
            "sure_sn": sure_sn,
            "throughput_oge_sn": throughput,
            "toplam_bloke_ms": toplam_bloke_ms,
            "mutex_bekleme_ms": mutex_bekleme_ms,
            "kosul_bekleme_ms": kosul_bekleme_ms,
            "deadlock_sayisi": deadlock_sayisi,
            "kilit_zaman_asimi": kilit_zaman_asimi,
        })

with (OUT / "experiment_results.csv").open("w", newline="", encoding="utf-8") as f:
    w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)

with (OUT / "experiment_thread_bloke.csv").open("w", newline="", encoding="utf-8") as f:
    w = csv.DictWriter(f, fieldnames=["scenario", "run", "thread_id", "bloke_ms", "bekleme_sayisi"])
    w.writeheader()
    w.writerows(thread_rows)

SUMMARY_METRICS = [
    "sure_sn", "ilk_uretim", "ara_uretim", "nihai_tuketim", "ara_tuketim",
    "throughput_oge_sn", "bekleme_sayisi", "ortalama_bekleme_ms",
    "toplam_bloke_ms", "mutex_bekleme_ms", "kosul_bekleme_ms", "hesaplama_uyku_ms",
    "thread_ort_bloke_ms", "bloke_olay_sayisi", "cekisme_olay_sayisi",
    "deadlock_sayisi", "deadlock_sikligi_sn", "kilit_zaman_asimi",
    "cpu_yuzde", "tamponda_kalan", "yarim_aktarim",
]

summary_rows = []
summary_by_sc = {}
for sc in SCENARIOS:
    sc_rows = [r for r in rows if r["scenario"] == sc]
    summary_by_sc[sc] = {}
    for m in SUMMARY_METRICS:
        vals = [float(r[m]) for r in sc_rows]
        mean_v = statistics.mean(vals)
        sd_v = statistics.stdev(vals) if len(vals) > 1 else 0.0
        summary_by_sc[sc][m] = {"mean": mean_v, "sd": sd_v, "min": min(vals), "max": max(vals)}
        summary_rows.append({
            "scenario": sc, "metric": m, "n": len(vals),
            "mean": f"{mean_v:.6f}", "std_dev": f"{sd_v:.6f}",
            "min": f"{min(vals):.6f}", "max": f"{max(vals):.6f}",
        })

with (OUT / "experiment_summary.csv").open("w", newline="", encoding="utf-8") as f:
    w = csv.DictWriter(f, fieldnames=["scenario", "metric", "n", "mean", "std_dev", "min", "max"])
    w.writeheader()
    w.writerows(summary_rows)

# Compare R4 vs R6
r4_sum = {}
with (ROOT / "results" / "r4" / "experiment_summary.csv").open(encoding="utf-8") as f:
    for r in csv.DictReader(f):
        r4_sum[(r["scenario"], r["metric"])] = float(r["mean"])

cmp_rows = []
for sc in SCENARIOS:
    for m in ["throughput_oge_sn", "ortalama_bekleme_ms", "toplam_bloke_ms", "thread_ort_bloke_ms", "deadlock_sayisi", "cpu_yuzde"]:
        r4v = r4_sum[(sc, m)]
        r6v = summary_by_sc[sc][m]["mean"]
        cmp_rows.append({
            "scenario": sc, "metric": m,
            "r4_mean": f"{r4v:.6f}", "r6_mean": f"{r6v:.6f}",
            "delta": f"{(r6v - r4v):+.6f}",
        })

with (OUT / "r4_vs_r6_comparison.csv").open("w", newline="", encoding="utf-8") as f:
    w = csv.DictWriter(f, fieldnames=["scenario", "metric", "r4_mean", "r6_mean", "delta"])
    w.writeheader()
    w.writerows(cmp_rows)

# Manifest
def git_out(args):
    return subprocess.check_output(["git", "-C", str(ROOT)] + args, text=True).strip()

src_files = sorted(list((ROOT / "src").glob("*.c")) + list((ROOT / "src").glob("*.h")) +
                   list((ROOT / "src" / "common").glob("*.c")) + list((ROOT / "src" / "common").glob("*.h")))
cfg_files = [ROOT / "configs" / f"{sc}.cfg" for sc in SCENARIOS]

manifest = {
    "generated_utc": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    "repository": str(ROOT),
    "git_branch": git_out(["rev-parse", "--abbrev-ref", "HEAD"]),
    "git_head": git_out(["rev-parse", "HEAD"]),
    "protocol": {
        "scenarios": SCENARIOS, "duration_sec_per_run": 60, "repeats_per_scenario": 3,
        "total_runs": len(rows), "execution_mode": "sequential", "silent_mode": True,
        "timeout_sec": 90, "failed_runs": 0, "all_conservation_passed": True,
    },
    "build": {
        "compiler": subprocess.check_output(["gcc", "--version"], text=True).splitlines()[0],
        "flags": "-std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread",
        "binary": "uretici_tuketici",
        "binary_sha256": sha256_file(ROOT / "uretici_tuketici") if (ROOT / "uretici_tuketici").exists() else None,
    },
    "source_sha256": {str(p.relative_to(ROOT)): sha256_file(p) for p in src_files},
    "config_sha256": {str(p.relative_to(ROOT)): sha256_file(p) for p in cfg_files},
    "outputs": {
        "experiment_results_csv": "results/r6/experiment_results.csv",
        "experiment_thread_bloke_csv": "results/r6/experiment_thread_bloke.csv",
        "experiment_summary_csv": "results/r6/experiment_summary.csv",
        "r4_vs_r6_comparison_csv": "results/r6/r4_vs_r6_comparison.csv",
        "experiment_environment_txt": "results/r6/experiment_environment.txt",
        "runner_script": "results/r6/run_r6_experiments.sh",
        "charts": [
            "results/r6/charts/throughput_comparison.svg",
            "results/r6/charts/wait_and_block_comparison.svg",
            "results/r6/charts/cpu_and_deadlock_comparison.svg",
            "results/r6/charts/item_flow_accounting.svg",
        ],
    },
    "runs": manifest_runs,
}
(OUT / "experiment_manifest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

# SVG Charts
PALETTE = ["#2563EB", "#059669", "#D97706", "#DC2626", "#7C3AED"]

def svg_header(w, h, title, subtitle):
    return [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<rect width="100%" height="100%" fill="#FFFFFF"/>',
        '<style>text{font-family:"DejaVu Sans",Arial,sans-serif;fill:#1F2937;}.title{font-size:18px;font-weight:bold;}.sub{font-size:12px;fill:#4B5563;}.axis{font-size:11px;fill:#374151;}.val{font-size:11px;font-weight:bold;fill:#111827;}.grid{stroke:#E5E7EB;stroke-width:1;}.axline{stroke:#6B7280;stroke-width:1.5;}</style>',
        f'<text x="{w/2:.1f}" y="30" text-anchor="middle" class="title">{title}</text>',
        f'<text x="{w/2:.1f}" y="50" text-anchor="middle" class="sub">{subtitle}</text>',
    ]

def nice_max(val):
    if val <= 0:
        return 1.0
    exp = math.floor(math.log10(val))
    base = 10 ** exp
    for mult in [1, 1.2, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10]:
        if mult * base >= val * 1.12:
            return mult * base
    return 10 * base

def make_bar_chart(filename, title, subtitle, y_label, means, sds, fmt="{:.2f}"):
    W, H = 760, 440
    ML, MR, MT, MB = 80, 35, 75, 70
    PW, PH = W - ML - MR, H - MT - MB
    ymax = nice_max(max(m + s for m, s in zip(means, sds)))
    out = svg_header(W, H, title, subtitle)
    for i in range(6):
        yv = ymax * i / 5.0
        y = MT + PH - (yv / ymax) * PH
        out.append(f'<line x1="{ML}" y1="{y:.1f}" x2="{ML+PW}" y2="{y:.1f}" class="grid"/>')
        out.append(f'<text x="{ML-10}" y="{y+4:.1f}" text-anchor="end" class="axis">{yv:.1f}</text>')
    out.append(f'<line x1="{ML}" y1="{MT}" x2="{ML}" y2="{MT+PH}" class="axline"/>')
    out.append(f'<line x1="{ML}" y1="{MT+PH}" x2="{ML+PW}" y2="{MT+PH}" class="axline"/>')
    out.append(f'<text x="22" y="{MT+PH/2:.1f}" text-anchor="middle" class="axis" transform="rotate(-90 22 {MT+PH/2:.1f})">{y_label}</text>')
    slot = PW / len(SCENARIOS)
    bw = slot * 0.54
    for idx, sc in enumerate(SCENARIOS):
        cx = ML + slot * (idx + 0.5)
        m, s = means[idx], sds[idx]
        bh = (m / ymax) * PH
        by = MT + PH - bh
        out.append(f'<rect x="{cx-bw/2:.1f}" y="{by:.1f}" width="{bw:.1f}" height="{bh:.1f}" rx="4" fill="{PALETTE[idx]}" opacity="0.9"/>')
        if s > 0:
            y_hi = MT + PH - (min(ymax, m + s) / ymax) * PH
            y_lo = MT + PH - (max(0.0, m - s) / ymax) * PH
            out.append(f'<line x1="{cx:.1f}" y1="{y_hi:.1f}" x2="{cx:.1f}" y2="{y_lo:.1f}" stroke="#111827" stroke-width="2"/>')
            out.append(f'<line x1="{cx-6:.1f}" y1="{y_hi:.1f}" x2="{cx+6:.1f}" y2="{y_hi:.1f}" stroke="#111827" stroke-width="2"/>')
            out.append(f'<line x1="{cx-6:.1f}" y1="{y_lo:.1f}" x2="{cx+6:.1f}" y2="{y_lo:.1f}" stroke="#111827" stroke-width="2"/>')
        out.append(f'<text x="{cx:.1f}" y="{by-8:.1f}" text-anchor="middle" class="val">{fmt.format(m)}</text>')
        out.append(f'<text x="{cx:.1f}" y="{MT+PH+22}" text-anchor="middle" class="axis" style="font-weight:bold">{sc}</text>')
        out.append(f'<text x="{cx:.1f}" y="{MT+PH+38}" text-anchor="middle" class="sub">±{s:.2f}</text>')
    out.append("</svg>")
    filename.write_text("\n".join(out) + "\n", encoding="utf-8")

def make_grouped_bar_chart(filename, title, subtitle, y_label, series, fmt="{:.1f}"):
    W, H = 820, 460
    ML, MR, MT, MB = 85, 35, 90, 70
    PW, PH = W - ML - MR, H - MT - MB
    ymax = nice_max(max(max(vals) for _, _, vals in series))
    out = svg_header(W, H, title, subtitle)
    lx = ML
    for name, color, _ in series:
        out.append(f'<rect x="{lx}" y="62" width="12" height="12" rx="2" fill="{color}"/>')
        out.append(f'<text x="{lx+18}" y="72" class="axis">{name}</text>')
        lx += 205
    for i in range(6):
        yv = ymax * i / 5.0
        y = MT + PH - (yv / ymax) * PH
        out.append(f'<line x1="{ML}" y1="{y:.1f}" x2="{ML+PW}" y2="{y:.1f}" class="grid"/>')
        out.append(f'<text x="{ML-10}" y="{y+4:.1f}" text-anchor="end" class="axis">{yv:.0f}</text>')
    out.append(f'<line x1="{ML}" y1="{MT}" x2="{ML}" y2="{MT+PH}" class="axline"/>')
    out.append(f'<line x1="{ML}" y1="{MT+PH}" x2="{ML+PW}" y2="{MT+PH}" class="axline"/>')
    out.append(f'<text x="22" y="{MT+PH/2:.1f}" text-anchor="middle" class="axis" transform="rotate(-90 22 {MT+PH/2:.1f})">{y_label}</text>')
    slot = PW / len(SCENARIOS)
    n_s = len(series)
    bw = (slot * 0.72) / n_s
    for idx, sc in enumerate(SCENARIOS):
        base_x = ML + slot * idx + slot * 0.14
        for s_i, (_, color, vals) in enumerate(series):
            v = vals[idx]
            bh = (v / ymax) * PH
            by = MT + PH - bh
            bx = base_x + s_i * bw
            out.append(f'<rect x="{bx:.1f}" y="{by:.1f}" width="{bw-3:.1f}" height="{bh:.1f}" rx="3" fill="{color}" opacity="0.9"/>')
            out.append(f'<text x="{bx+(bw-3)/2:.1f}" y="{by-5:.1f}" text-anchor="middle" style="font-size:9px;font-weight:bold">{fmt.format(v)}</text>')
        cx = ML + slot * (idx + 0.5)
        out.append(f'<text x="{cx:.1f}" y="{MT+PH+24}" text-anchor="middle" class="axis" style="font-weight:bold">{sc}</text>')
    out.append("</svg>")
    filename.write_text("\n".join(out) + "\n", encoding="utf-8")

make_bar_chart(
    CHARTS / "throughput_comparison.svg",
    "R6 Senaryo Bazli Verim (Throughput) Karsilastirmasi",
    "60 sn x 3 tekrar (ortalama ± standart sapma, yalnizca nihai tuketim)",
    "Throughput (oge / sn)",
    [summary_by_sc[s]["throughput_oge_sn"]["mean"] for s in SCENARIOS],
    [summary_by_sc[s]["throughput_oge_sn"]["sd"] for s in SCENARIOS],
)
make_grouped_bar_chart(
    CHARTS / "wait_and_block_comparison.svg",
    "R6 Ortalama Bekleme ve Thread Basina Gercek Bloke Suresi",
    "60 sn x 3 tekrar ortalamasi (mutex + kosul bloke suresi, kritik bolge haric)",
    "Sure (ms / thread-ort sn x 10)",
    [
        ("Ort. Islem Bekleme (ms)", "#2563EB", [summary_by_sc[s]["ortalama_bekleme_ms"]["mean"] for s in SCENARIOS]),
        ("Thread Ort. Bloke (sn x 10)", "#DC2626", [summary_by_sc[s]["thread_ort_bloke_ms"]["mean"] / 100.0 for s in SCENARIOS]),
    ],
)
make_bar_chart(
    CHARTS / "cpu_and_deadlock_comparison.svg",
    "R6 Surec CPU Kullanimi (%) Karsilastirmasi",
    "60 sn olcum araligi (ortalama ± SD) | D3 WFG Deadlock: R1=0, R2=8, R3=2 (ort. 3.33)",
    "CPU Kullanimi (%)",
    [summary_by_sc[s]["cpu_yuzde"]["mean"] for s in SCENARIOS],
    [summary_by_sc[s]["cpu_yuzde"]["sd"] for s in SCENARIOS],
    fmt="{:.2f}%",
)
make_grouped_bar_chart(
    CHARTS / "item_flow_accounting.svg",
    "R6 Oge Akisi: Ilk Uretim, Nihai Tuketim ve Ara Aktarim",
    "60 sn x 3 tekrar ortalamasi (D5 dongulu ara aktarım verimi sisirmez)",
    "Oge Sayisi (60 sn)",
    [
        ("Ilk Uretim", "#059669", [summary_by_sc[s]["ilk_uretim"]["mean"] for s in SCENARIOS]),
        ("Nihai Tuketim", "#2563EB", [summary_by_sc[s]["nihai_tuketim"]["mean"] for s in SCENARIOS]),
        ("Ara Uretim (Aktarim)", "#D97706", [summary_by_sc[s]["ara_uretim"]["mean"] for s in SCENARIOS]),
    ],
    fmt="{:.0f}",
)

print("=== R6 SUMMARY ===")
for sc in SCENARIOS:
    s = summary_by_sc[sc]
    print(
        f"{sc}: TP={s['throughput_oge_sn']['mean']:.2f}+-{s['throughput_oge_sn']['sd']:.2f} "
        f"OrtBekl={s['ortalama_bekleme_ms']['mean']:.3f}ms "
        f"Bloke={s['toplam_bloke_ms']['mean']:.1f}ms (Mutex={s['mutex_bekleme_ms']['mean']:.1f}ms, Kosul={s['kosul_bekleme_ms']['mean']:.1f}ms) "
        f"ThBloke={s['thread_ort_bloke_ms']['mean']:.1f}ms "
        f"CPU={s['cpu_yuzde']['mean']:.2f}% DL={s['deadlock_sayisi']['mean']:.2f} ZA={s['kilit_zaman_asimi']['mean']:.2f}"
    )
print("=== R4 vs R6 KEY DIFFS ===")
for sc in SCENARIOS:
    r4_b = r4_sum[(sc, "toplam_bloke_ms")]
    r6_b = summary_by_sc[sc]["toplam_bloke_ms"]["mean"]
    r4_tp = r4_sum[(sc, "throughput_oge_sn")]
    r6_tp = summary_by_sc[sc]["throughput_oge_sn"]["mean"]
    print(f"{sc}: TP R4={r4_tp:.2f} -> R6={r6_tp:.2f} | ToplamBloke R4={r4_b:.1f}ms -> R6={r6_b:.1f}ms")
print("R6_ANALYSIS_OK")
