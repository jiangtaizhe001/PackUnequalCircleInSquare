#!/usr/bin/env python3
import sys, os, math, csv, random, statistics, collections

BASE = "PackUnequalCircleInSquare/Data/0.Baseline.txt"
HIT_TOL = 1e-10

def load_baseline():
    kb = {}
    for line in open(BASE, encoding="utf-8"):
        p = line.rstrip("\n").split("\t")
        if len(p) >= 6:
            kb[p[1]] = float(p[5])
    return kb

def load_log(path, kb):
    rows = []
    for line in open(path, encoding="utf-8", errors="replace"):
        p = line.rstrip("\n").split("\t")
        if len(p) < 5:
            continue
        inst, seed = p[0], int(p[1])
        if inst not in kb:
            continue
        found = float(p[2]); ms = int(float(p[3]))
        viol = [float(x) for x in p[4:] if x.strip() != ""]
        feasible = all(abs(v) <= 1e-6 for v in viol) if viol else True
        best = kb[inst]
        gap = max(0.0, found - best) / best
        hit = int(feasible and found <= best + HIT_TOL)
        rows.append(dict(inst=inst, seed=seed, found=found, ms=ms,
                         feasible=feasible, gap=gap, hit=hit))
    return rows

def summarize(rows):
    out = {}
    for inst in sorted({r["inst"] for r in rows}, key=lambda s: (int(s[1:].split("s")[0].split("i")[0]), s)):
        rs = [r for r in rows if r["inst"] == inst]
        gaps = [r["gap"] * 100 for r in rs]
        out[inst] = dict(n=len(rs), feas=sum(r["feasible"] for r in rs),
                         hits=sum(r["hit"] for r in rs),
                         mean=statistics.mean(gaps), median=statistics.median(gaps),
                         worst=max(gaps), best=min(gaps),
                         mean_ms=statistics.mean(r["ms"] for r in rs))
    return out

def print_summary(name, rows):
    s = summarize(rows)
    gaps = [r["gap"] * 100 for r in rows]
    hits = sum(r["hit"] for r in rows)
    print(f"== {name}: runs={len(rows)} feas={sum(r['feasible'] for r in rows)} hits={hits} ({100*hits/max(1,len(rows)):.2f}%) mean={statistics.mean(gaps):.4f}pp median={statistics.median(gaps):.4f}pp worst={max(gaps):.4f}pp")
    for inst, v in s.items():
        print(f"  {inst:9s} n={v['n']:2d} feas={v['feas']:2d} hits={v['hits']:2d} mean={v['mean']:.4f}pp med={v['median']:.4f} best={v['best']:.4f} worst={v['worst']:.4f} ms={v['mean_ms']:.0f}")
    return s

def paired(a_rows, b_rows, iters=50000, rng_seed=20261218):
    a = {(r["inst"], r["seed"]): r for r in a_rows}
    b = {(r["inst"], r["seed"]): r for r in b_rows}
    keys = sorted(set(a) & set(b))
    if not keys:
        print("  no paired keys")
        return
    insts = sorted({k[0] for k in keys})
    diffs = {k: b[k]["gap"] - a[k]["gap"] for k in keys}
    hdiffs = {k: b[k]["hit"] - a[k]["hit"] for k in keys}
    n = len(keys)
    mean_d = statistics.mean(diffs[k] for k in keys) * 100
    hit_a = sum(a[k]["hit"] for k in keys); hit_b = sum(b[k]["hit"] for k in keys)
    rng = random.Random(rng_seed)
    boots_d = []; boots_h = []
    by_inst = {inst: [k for k in keys if k[0] == inst] for inst in insts}
    for _ in range(iters):
        chosen = [rng.choice(insts) for _ in insts]
        ds = [diffs[k] for inst in chosen for k in by_inst[inst]]
        hs = [hdiffs[k] for inst in chosen for k in by_inst[inst]]
        boots_d.append(statistics.mean(ds) * 100)
        boots_h.append(statistics.mean(hs) * 100)
    boots_d.sort(); boots_h.sort()
    def ci(v): return (v[int(0.025 * (len(v)-1))], v[int(0.975 * (len(v)-1))])
    cd = ci(boots_d); ch = ci(boots_h)
    print(f"== paired B-A: pairs={n} mean_delta_gap={mean_d:+.4f}pp CI[{cd[0]:+.4f},{cd[1]:+.4f}] hits A={hit_a} B={hit_b} delta_hit_rate={100*(hit_b-hit_a)/n:+.2f}pp CI[{ch[0]:+.2f},{ch[1]:+.2f}]")
    better = sum(1 for k in keys if b[k]["gap"] < a[k]["gap"] - 1e-12)
    worse = sum(1 for k in keys if b[k]["gap"] > a[k]["gap"] + 1e-12)
    equal = n - better - worse
    print(f"   per-pair B better/equal/worse: {better}/{equal}/{worse}")
    # per-instance deltas
    for inst in insts:
        ks = by_inst[inst]
        gd = [b[k]["gap"] - a[k]["gap"] for k in ks]
        print(f"   {inst:9s} delta_gap={statistics.mean(gd)*100:+.4f}pp delta_hits={sum(b[k]['hit']-a[k]['hit'] for k in ks):+d}")

if __name__ == "__main__":
    if len(sys.argv) < 2:
        print("usage: analyze_exp.py <log1> [log2 ...]"); sys.exit(1)
    kb = load_baseline()
    data = []
    for p in sys.argv[1:]:
        rows = load_log(p, kb)
        name = os.path.basename(p)
        print_summary(name, rows)
        data.append((name, rows))
    if len(data) >= 2:
        base_name, base_rows = data[0]
        for name, rows in data[1:]:
            print_summary(f"{name} vs {base_name}", []) if False else None
            paired(base_rows, rows)
