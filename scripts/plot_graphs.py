#!/usr/bin/env python3
"""Turns the CSV files in results/ into PNG graphs in results/ (needs: pip install matplotlib).
   python3 scripts/plot_graphs.py
Each graph is made only if its CSV exists, so you can run it after any benchmark."""
import csv, os, statistics, sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "results")
BLUE, ORANGE, GRID, INK = "#2a6fdb", "#d9822b", "#e3e3e3", "#222222"

def rows(name):
    p = os.path.join(R, name)
    if not os.path.exists(p):
        print("skip (no file):", name); return None
    with open(p) as f:
        return list(csv.DictReader(f))

def group(rs, key, val, only_ok=False):
    g = {}
    for r in rs:
        if only_ok and r.get("status") != "ok": continue
        g.setdefault(r[key], []).append(float(r[val]))
    return g

def style(ax, xlabel, ylabel, title):
    ax.set_xlabel(xlabel, color=INK); ax.set_ylabel(ylabel, color=INK)
    ax.set_title(title, color=INK, loc="left", fontsize=12)
    ax.grid(axis="y", color=GRID); ax.set_axisbelow(True)
    for s in ("top", "right"): ax.spines[s].set_visible(False)

def line_chart(g, xlabel, ylabel, title, out):
    xs = sorted(g, key=float)
    ys = [statistics.mean(g[x]) for x in xs]
    fig, ax = plt.subplots(figsize=(6.4, 4), dpi=150)
    for x in xs: ax.scatter([float(x)] * len(g[x]), g[x], s=14, color=BLUE, alpha=.35)
    ax.plot([float(x) for x in xs], ys, "-o", color=BLUE, lw=2, ms=6)
    ax.set_ylim(bottom=0); style(ax, xlabel, ylabel, title)
    fig.tight_layout(); fig.savefig(os.path.join(R, out)); plt.close(fig); print("wrote", out)

def bar_chart(g, order, xlabel, ylabel, title, out):
    xs = [k for k in order if k in g]
    ys = [statistics.mean(g[x]) for x in xs]
    fig, ax = plt.subplots(figsize=(6.4, 4), dpi=150)
    bars = ax.bar(xs, ys, color=[BLUE, ORANGE, BLUE, ORANGE][:len(xs)], width=.5)
    for b, y in zip(bars, ys): ax.text(b.get_x() + b.get_width() / 2, y, f"{y:.1f}s", ha="center", va="bottom", color=INK)
    style(ax, xlabel, ylabel, title)
    fig.tight_layout(); fig.savefig(os.path.join(R, out)); plt.close(fig); print("wrote", out)

r = rows("reliable_vs_loss.csv")
if r:
    line_chart(group(r, "loss_percent", "time_s"), "packet loss (%)", "time to send 1000 packets (s)",
               "Reliable layer: time vs packet loss", "graph_reliable_time.png")
    line_chart(group(r, "loss_percent", "retransmissions"), "packet loss (%)", "retransmissions",
               "Reliable layer: retransmissions vs packet loss", "graph_reliable_retx.png")
r = rows("download_vs_loss.csv")
if r:
    line_chart(group(r, "loss_percent", "time_s", True), "packet loss (%)", "download time (s)",
               "File download time vs packet loss", "graph_download_loss.png")
r = rows("download_vs_sources.csv")
if r:
    bar_chart(group(r, "sources", "time_s", True), ["1", "2", "3"], "number of source peers", "download time (s)",
              "File download time vs number of sources", "graph_download_sources.png")
r = rows("download_crash.csv")
if r:
    bar_chart(group(r, "scenario", "time_s", True), ["no crash", "source killed"], "", "download time (s)",
              "Download with a source peer crashing", "graph_download_crash.png")
