# Reproduction scripts

- `analyze_exp.py`: pure-Python paired analyzer. Run from the repository root, e.g.
  `python docs/alg1-p1-contact-tol-data/scripts/analyze_exp.py docs/alg1-p1-contact-tol-data/stage2-fixed/run.log docs/alg1-p1-contact-tol-data/stage2-max1e3/run.log`.
- `sweep.cpp`: Stage-0 offline threshold sweep over the archived `.snap` files. Compile from the repository root:
  `g++ -std=c++17 -O2 -I PackUnequalCircleInSquare/Src docs/alg1-p1-contact-tol-data/scripts/sweep.cpp -o /tmp/sweep`
  then run `/tmp/sweep <sweep.csv> docs/alg1-p1-contact-tol-data/stage0/snapshots/*.snap`.
  The script uses the current `PackUnequalCircleInSquare.cpp` and pins the Stage-0 adaptive setting to `contactTolMax=1e-2` internally.
- `collect_snapshots.py`: collects 4 s snapshots with `pucs_dump.exe`; it expects the temporary dump hook in `dump_snippet.txt`.
