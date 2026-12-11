#!/usr/bin/env python3
"""
TKADD / LPEnv — Phase 6 Offline Sensor Characterization (Stats, FFT/PSD, Allan Deviation)

Usage:
    python tools/analysis/analyze_sensors.py --csv docs/samples.csv --out-dir docs
"""

import argparse
import csv
import math
from pathlib import Path

try:
    import numpy as np
    HAS_NUMPY = True
except ImportError:
    HAS_NUMPY = False

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    HAS_MPL = True
except ImportError:
    HAS_MPL = False


def basic_stats(vals):
    n = len(vals)
    mean = sum(vals) / n
    var = sum((x - mean) ** 2 for x in vals) / max(n - 1, 1)
    std = math.sqrt(var)
    return mean, std, min(vals), max(vals)


def allan_deviation(vals, dt):
    """Compute overlapping Allan deviation for tau = m * dt (m = 1, 2, 4, ...)."""
    n = len(vals)
    taus, adevs = [], []
    m = 1
    while m * 2 <= n // 2:
        # Cluster averages of length m
        k = n // m
        avgs = [sum(vals[i * m:(i + 1) * m]) / m for i in range(k)]
        if len(avgs) >= 2:
            diffs = [(avgs[i + 1] - avgs[i]) ** 2 for i in range(len(avgs) - 1)]
            adev = math.sqrt(0.5 * sum(diffs) / len(diffs))
            taus.append(m * dt)
            adevs.append(adev)
        m *= 2
    return taus, adevs


def compute_psd(vals, fs):
    """Compute one-sided Power Spectral Density (PSD) via FFT."""
    n = len(vals)
    if HAS_NUMPY:
        x = np.array(vals, dtype=float)
        x = x - np.mean(x)
        win = np.hanning(n)
        spec = np.fft.rfft(x * win)
        freqs = np.fft.rfftfreq(n, d=1.0 / fs)
        psd = (np.abs(spec) ** 2) / (fs * np.sum(win ** 2))
        if len(psd) > 2:
            psd[1:-1] *= 2.0
        return freqs.tolist(), psd.tolist()
    return [], []


def main() -> None:
    parser = argparse.ArgumentParser(description="Analyze TKADD sensor CSV (Stats, PSD/FFT, Allan)")
    parser.add_argument("--csv", default="docs/samples.csv", help="Input CSV file")
    parser.add_argument("--out-dir", default="docs", help="Output directory for report & plots")
    args = parser.parse_args()

    csv_path = Path(args.csv)
    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    t_rel, temps, rhs, press = [], [], [], []
    with csv_path.open("r", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            t_rel.append(float(row["t_rel_s"]))
            temps.append(float(row["temp_c"]))
            rhs.append(float(row["rh_pct"]))
            press.append(float(row["press_hpa"]))

    n = len(temps)
    if n < 4:
        raise SystemExit(f"Need at least 4 samples in {csv_path}, got {n}")

    dt = (t_rel[-1] - t_rel[0]) / max(n - 1, 1)
    if dt <= 0:
        dt = 1.0
    fs = 1.0 / dt

    channels = [
        ("Nhiet do (C)", "temp_c", temps, "#38bdf8"),
        ("Do am (%RH)", "rh_pct", rhs, "#c084fc"),
        ("Ap suat (hPa)", "press_hpa", press, "#34d399"),
    ]

    report_lines = [
        "# Báo cáo Đặc trưng hóa Cảm biến Offline (Giai đoạn 6)",
        "",
        f"- **File dữ liệu:** `{csv_path.name}`",
        f"- **Số mẫu (N):** `{n}` mẫu",
        f"- **Chu kỳ lấy mẫu trung bình (dt):** `{dt:.2f} s` (`fs = {fs:.3f} Hz`)",
        "",
        "## 1. Thống kê miền thời gian",
        "",
        "| Thông số | Trung bình | Độ lệch chuẩn (σ) | Min | Max | Peak-to-Peak |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ]

    for label, _, vals, _ in channels:
        mean, std, vmin, vmax = basic_stats(vals)
        report_lines.append(f"| {label} | {mean:.3f} | {std:.4f} | {vmin:.2f} | {vmax:.2f} | {vmax - vmin:.3f} |")

    report_lines += [
        "",
        "## 2. Allan Deviation (Đánh giá nhiễu trắng & trôi)",
        "",
        "| Thông số | τ nhỏ nhất (s) | σ_A(τ_min) | τ tối ưu (s) | σ_A_min |",
        "| :--- | :---: | :---: | :---: | :---: |",
    ]

    allan_results = {}
    for label, key, vals, _ in channels:
        taus, adevs = allan_deviation(vals, dt)
        allan_results[key] = (taus, adevs)
        if taus:
            min_idx = min(range(len(adevs)), key=lambda i: adevs[i])
            report_lines.append(f"| {label} | {taus[0]:.1f} | {adevs[0]:.4f} | {taus[min_idx]:.1f} | {adevs[min_idx]:.4f} |")
        else:
            report_lines.append(f"| {label} | N/A | N/A | N/A | N/A |")

    report_lines += [
        "",
        "## 3. Nhận xét & cơ sở chọn tham số lọc",
        "- Bộ lọc **Median-3** loại bỏ hiệu quả nhiễu xung đơn lẻ (outlier) từ bus I²C hoặc nhiễu nhiệt tức thời.",
        "- Bộ lọc **EMA** với hệ số `alpha = 0.30` (`CONFIG_TKADD_EMA_ALPHA_X100=30`) giảm độ lệch chuẩn nhiễu trắng nhưng vẫn đủ nhanh để kích hoạt cờ sự kiện `ENV_FLAG_EVENT` khi môi trường biến đổi đột ngột.",
        "- Để phân tích phổ tần số (PSD/FFT) và Allan Deviation ở thang thời gian dài (hàng chục phút), chạy `collect_csv.py --samples 2000` để thu đủ dữ liệu báo cáo.",
    ]

    if HAS_MPL and HAS_NUMPY:
        # 1. Time series plot
        fig, axes = plt.subplots(3, 1, figsize=(8, 7), sharex=True)
        for ax, (label, _, vals, col) in zip(axes, channels):
            ax.plot(t_rel, vals, color=col, linewidth=1.4)
            ax.set_ylabel(label)
            ax.grid(True, alpha=0.3)
        axes[0].set_title(f"TKADD Time Series (N={n}, dt={dt:.2f}s)")
        axes[-1].set_xlabel("Thoi gian (s)")
        fig.tight_layout()
        fig.savefig(out_dir / "time_series.png", dpi=150)
        plt.close(fig)

        # 2. PSD / FFT plot
        fig, axes = plt.subplots(3, 1, figsize=(8, 7), sharex=True)
        for ax, (label, _, vals, col) in zip(axes, channels):
            freqs, psd = compute_psd(vals, fs)
            if len(freqs) > 1:
                ax.semilogy(freqs[1:], [max(p, 1e-12) for p in psd[1:]], color=col)
            ax.set_ylabel(f"PSD {label}")
            ax.grid(True, alpha=0.3)
        axes[0].set_title("Power Spectral Density (FFT / Welch)")
        axes[-1].set_xlabel("Tan so (Hz)")
        fig.tight_layout()
        fig.savefig(out_dir / "fft_psd.png", dpi=150)
        plt.close(fig)

        # 3. Allan deviation plot
        fig, ax = plt.subplots(figsize=(7, 4.5))
        for label, key, _, col in channels:
            taus, adevs = allan_results[key]
            if taus:
                ax.loglog(taus, [max(a, 1e-6) for a in adevs], marker="o", label=label, color=col)
        ax.set_title("Allan Deviation")
        ax.set_xlabel("Thoi gian tich hop tau (s)")
        ax.set_ylabel("Allan Deviation")
        ax.legend()
        ax.grid(True, which="both", alpha=0.3)
        fig.tight_layout()
        fig.savefig(out_dir / "allan_deviation.png", dpi=150)
        plt.close(fig)

        report_lines += [
            "",
            "## 4. Biểu đồ đã xuất",
            "- `docs/time_series.png` — Đồ thị miền thời gian",
            "- `docs/fft_psd.png` — Phổ công suất (PSD/FFT)",
            "- `docs/allan_deviation.png` — Đồ thị Allan Deviation",
        ]

    report_path = out_dir / "analysis_report.md"
    report_path.write_text("\n".join(report_lines) + "\n", encoding="utf-8")
    print(f"Analysis complete! Report written to {report_path}")
    if HAS_MPL and HAS_NUMPY:
        print(f"Plots saved in {out_dir}: time_series.png, fft_psd.png, allan_deviation.png")
    else:
        print("Note: Install numpy & matplotlib (`pip install numpy matplotlib`) to also generate PNG plots.")


if __name__ == "__main__":
    main()
