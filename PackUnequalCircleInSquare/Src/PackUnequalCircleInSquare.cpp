////////////////////////////////
/// usage : 1.	implementation for packing unequal circle in square solver.
/// 
/// note  : 1.	this file can be modified.
////////////////////////////////

#include "PackUnequalCircleInSquare.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <random>
#include <vector>

#ifdef SZX_LOCAL_DEBUG // the online judge will not define this macro, so file I/O and SvgDrawer stay local.
#include "SvgDrawer.h"

#include <fstream>
#include <iostream>
#endif // SZX_LOCAL_DEBUG


namespace szx {


// =============================================================================================
// Adaptive perturbations and event-driven billiard compaction (see `docs/alg1-opt.md`).
//
// The unit square model of the document is used: `a[i] = radii[i] / max(radii)` is the normalized
// radius, `s` is the common scale (the simulated radius of circle `i` is `a[i] * s`), and
// maximizing `s` minimizes the square side length `L = max(radii) / s`.
//
// Four sub namespaces are independent modules; none of them pulls in another one with
// `using namespace`.
// =============================================================================================
namespace jtz {

// ------------------------------ common : shared types and parameters -------------------------
namespace common {

typedef std::vector<Coord2d> Positions;

const Coord Pi = 3.14159265358979323846;
const Coord TwoPi = 2.0 * Pi;
const Coord Inf = 1e300;

// a circle layout inside the unit square.
struct Layout {
	Positions p; // centers inside the unit square.
	Coord s;     // common scale.

	Layout() : s(0.0) {}
	Layout(const Positions& pos, Coord scale) : p(pos), s(scale) {}
};

// plain names are used instead of `min`/`max` so that platform macros cannot interfere.
inline Coord min2(Coord x, Coord y) { return (x < y) ? x : y; }
inline Coord max2(Coord x, Coord y) { return (x > y) ? x : y; }

struct Rng {
	std::mt19937 gen;
	std::uniform_real_distribution<Coord> uni;

	explicit Rng(int seed) : gen(static_cast<unsigned int>(seed)), uni(0.0, 1.0) {}

	Coord random01() { return uni(gen); }
	Coord randomIn(Coord lb, Coord ub) { return lb + (ub - lb) * uni(gen); }
	// uniform integer inside [0, bound).
	int randomInt(int bound) {
		const int i = static_cast<int>(uni(gen) * static_cast<Coord>(bound));
		return (i < bound) ? i : (bound - 1);
	}
};

// tunable parameters (the starting values come from the table of docs/alg1.md).
struct Params {
	Coord eta;                 // relative safety margin of a feasible snapshot.
	bool useSweptBoxes = true;
	bool allowWorsening = true;
	bool useSumtPolish = true;
	bool useVoidMoves = true;   // mechanism E: analytic void jump, swap and cyclic shift.
	bool useEnergyAcceptance = true; // mechanism C: accept by overlap-energy threshold.
	Coord energyProbe = 0.01;   // evaluation scale of mechanism C: s_e = (1 + probe) * s.
	Coord energyThetaInitial = 1e-4;
	Coord energyThetaMin = 1e-6;
	Coord energyThetaMax = 1e-2;
	Coord energyThetaFactor = 0.75;
	bool useFullEnergySearch = true; // mechanism C, complete fixed-container search.
	Coord energySearchFraction = 0.05; // tail share of the time budget reserved for it.
	Coord energyLargeSearchFraction = 0.25; // tail share for n >= energyAdaptiveMinCircles.
	Coord energyBurstBudgetFraction = 0.10; // extra main-loop C budget, as a share of time.
	int energyBurstEveryFailures = 10;      // trigger a C burst after this many failures.
	long long energyBurstMs = 80;           // maximum duration of one in-loop C burst.
	Coord energyRandomStartProb = 1.0;      // probability of an independent random start in C.
	Coord energyPerturb = 0.8;         // perturbation amplitude, in units of the target scale.
	int energyInnerIter = 40;          // threshold-search iterations at one fixed scale.
	int energyInnerNoImprove = 20;     // stop the inner search after this many non-improving moves.
	int energyInnerIterMax = 1000;     // paper 2's MaxIter; adaptively approached for large n.
	int energyInnerNoImproveMax = 400; // paper 1's MaxIter (consecutive non-improving moves).
	int energyAdaptiveMinCircles = 9;  // do not change the small-instance iteration budgets.
	int energyAdaptiveFullCircles = 32; // reach the paper-sized budgets at this n.
	long long energyAdaptiveMinTimeMs = 200; // short C bursts keep the small budget.
	Coord energyTrialBudgetFraction = 0.25; // per-trial share of a C slice; 0 disables the cap.
	long long energyTrialMinMs = 40; // floor of one trial so very short bursts still make progress.
	int energyTrialBudgetMinCircles = 32; // cap one trial only for the expensive large-n range.
	int energyLocalIter = 30;          // L-BFGS iterations per inner candidate.
	Coord energyGradTol = 1e-13;     // gradient tolerance in units of the target scale.
	Coord energyFeasibleTol = 1e-20;   // dimensionless E/s^2 threshold for a feasible candidate.
	bool useTwoStageLocal = true;      // mechanism B: coarse full-pair stage then neighbor-list stage.
	int twoStageMinCircles = 32;       // use the two-stage optimizer from this size upward.
	Coord twoStageCoarseGradTol = 1e-2;
	Coord twoStageFineGradTol = 1e-13;
	Coord twoStageDCut = 4.0;          // neighbour cut-off, in units of the common scale.
	bool useSrp = true;                // mechanism D: use SRP and URP adaptively.
	int srpImax = 50;                  // sequential perturbation rounds per SRP call.
	int srpSteps = 5;                  // short gradient steps after each SRP perturbation.
	Coord srpSigma = 4.0;              // gradient-step length coefficient.
	Coord srpBeta = 0.99;              // eta decay per SRP round.
	Coord srpEtaMin = 0.2;             // periodic SRP strength, in unit-radius units.
	Coord srpEtaMax = 0.45;
	int srpPeriod = 72;                // period of the periodic SRP strength.
	Coord thetaInitial = 0.001;
	Coord thetaMin = 1e-5;
	Coord thetaMax = 0.005;
	Coord thetaFactor = 0.75;
	Coord acceptRejectRatio = 0.5;
	Coord shrinkBase;          // base shrink ratio before a perturbation.
	Coord shrinkMax;
	Coord shrinkStep;          // shrink ratio increment per continuous failure.
	Coord alphaBase;           // displacement amplitude (times `a[i] * s`).
	Coord alphaMax;
	Coord alphaFailStep;
	Coord globalAlphaScale;    // amplitude scale of a global perturbation.
	Coord globalPerturbProb;   // probability of perturbing all circles.
	int perturbAttempts;       // max halvings of the amplitude in one perturbation.
	Coord kappa;               // initial growth rate, `g = kappa * s`.
	Coord mixDuration;         // simulated duration of the `g = 0` mixing segment.
	Coord segDuration;         // simulated duration of one growth segment.
	int eventPerCircle;        // collision budget of a segment (multiple of the circle number).
	int maxGrowthSegments;     // max growth segments of one compaction.
	int stallLimit;            // stalled segments that terminate one compaction.
	int restartLimit;          // continuous failures that trigger a restart.
	int gapRestartLimit;       // unsuccessful gap searches that trigger a fresh restart.
	int zeroEventLimit;        // consecutive zero time events that terminate a segment.
	long long timeMarginMs;    // reserve of the global time limit, spent by the deep polish.
	Coord acceptTol;           // relative side-length tolerance for acceptance.
	Coord boundTol;            // relative gap to the scale upper bound that stops the search.
	Coord reportSink;          // relative safety margin of every reported common scale.
	Coord sumtLambdaInit;      // first penalty factor of the SUMT stage.
	Coord sumtLambdaFactor;    // growth factor of the penalty factor.
	int sumtRounds;            // penalty rounds of the deep polish.
	int sumtInnerIter;         // iteration cap of one penalty subproblem (a fuse, not the target).
	Coord sumtGradTol;         // gradient tolerance that ends one penalty subproblem (papers use 1e-13).
	int exactMaxCircles;       // graphs above this size skip the two exact polish stages.
	bool useSumtLbfgs = true;   // P1: solve the SUMT augmented objective with L-BFGS.
	bool useSumtAdjacency = true; // P1: use the neighbour list in the fine SUMT stage.
	int sumtCoarseIter = 8;    // full-pair coarse L-BFGS iterations per SUMT penalty round.
	int sumtLbfgsIter = 400;   // L-BFGS iteration cap per SUMT round (separate from the LM fuse).
	bool useSumtLbfgsWarmStart = true; // carry the L-BFGS history across SUMT lambda rounds.
	Coord sumtDCut = 4.0;      // neighbour cutoff of the fine SUMT stage, in units of s.
	int sumtAdjRebuildLimit = 2; // neighbour-list rebuilds before the full-pair fallback.
	int sumtLbfgsMaxCircles = 0; // 0: no extra L-BFGS size cap; legacy LM keeps exactMaxCircles.
	int contactMaxCircles = 128; // dense contact-equation solve is skipped above this n (0: no cap).
	Coord contactTol;          // absolute gap below which a constraint counts as active.
	int contactIter;           // damped Newton iterations of the contact solve.
	bool useAdaptiveContactTol = false; // P1 experiment switch; disabled by default after no reproducible gain (docs/alg1-p1-contact-tol-repeat-results.md).
	Coord contactTolMax = 1e-3; // P1 measurement candidate cap (was 1e-2; see docs/alg1-p1-contact-tol-results.md).
	Coord contactTolFactor = 10.0; // geometric step of the adaptive threshold ladder.
	int contactTolMaxTries = 5; // maximum ladder increments after the base contactTol.
	Coord contactVoidTarget = 2.0; // target |V1| / n (paper 3 section b reference).
	Coord contactVoidBand = 0.25; // accepted relative band around the target |V1|.
	int contactAdaptiveMinCircles = 0; // experiment-only: enable adaptive threshold only for n >= this (inclusive; 0 = all).
	int contactRelativeSplit = 0; // experiment-only: second relative-cap tier starts at n >= this (inclusive; 0 = single tier).
	Coord contactTolRelMax = 0.0; // experiment-only: relative cap coefficient of the first tier (0 = use absolute contactTolMax).
	Coord contactTolRelMaxLarge = 0.0; // experiment-only: relative cap coefficient of the second tier (when split > 0).
	Coord swapRadiusTol = 0.25; // swap only circles whose normalised radii differ by at most this.
	Coord moveLossTol = 0.15;   // a discrete move must keep capScale >= (1-loss)*current.s.
	int chainLimit = 5;         // longest contact chain rotated by the cyclic shift.
	Coord voidShrinkTol = 0.15; // second void search at (1 - this) * scale when no void fits.
	Coord voidLambda = 1.0;     // 0: smallest fitting void, 1: largest fitting void (paper 3).
	Coord voidSlackOrderProb = 0.5; // probability of prioritising loose sources by chi.
	Coord voidBoundaryTol = 1e-6; // tolerance for a void touching the square boundary.
	bool useDoubleVoidJump = true; // second jump after rebuilding the contact/void graph.
	Coord voidDoubleJumpProb = 0.75; // probability of using the two-jump protocol.
	// P2 ablation default (docs/alg1-p2-ablation-results.md): V_FULL, i.e. all three P2
	// mechanisms stay enabled.  Stage 2 + independent validation (seed 20261222) combined
	// gave mean gap difference -0.020 pp (95% CI [-0.064, +0.022]) and hits 62->60 for
	// V_FULL vs V0, passing the pre-registered non-inferiority margin while the
	// neighbour-maintenance-only arm V_NM failed validation.  Keep the switches as A/B hooks.
	// P2 (docs/alg1-large-n.md): Hager-Zhang approximate-Wolfe line search for the L-BFGS solvers.
	bool useHagerZhangLineSearch = true;
	Coord hzDelta = 0.1;       // sufficient-decrease coefficient, in (0, 1/2).
	Coord hzSigma = 0.9;       // curvature coefficient, in (delta, 1).
	Coord hzExpandFactor = 5.0; // cap of one expansion step (non-bracketing iterates).
	int hzMaxEvals = 40;       // line-search evaluation cap.
	// P2: displacement-based neighbour-list maintenance (two-stage fixed-scale and SUMT).
	bool useNeighborMaintenance = true; // A/B switch: static lists when false.
	Coord sumtAdjMarginFraction = 0.5; // share of the geometric slack used before rebuilding.
	int twoStageAdjRebuildLimit = 2;   // neighbour-list rebuilds before the full-pair fallback.
	Coord twoStageAdjMarginFraction = 0.5; // same margin share for mechanism B.
	// P2: independent RSA / random-packing multi-start candidates.
	bool useRsaInit = true;
	Coord rsaDensity = 0.65;       // target packing fraction of RSA placement.
	Coord rsaShrinkFactor = 0.85;  // scale multiplier after a failed RSA trial.
	int rsaMaxTrials = 6;          // scale-decrease trials before falling back to restartLayout.
	int rsaAttemptsPerCircle = 64; // random samples per circle in one RSA trial.
	Coord randomPackDensity = 0.75; // target packing fraction of the overlapping random packing.
	int randomPackLocalIter = 30;  // fixed-scale L-BFGS iterations relaxing a random packing.
	int rsaInitCandidates = 1;     // extra density-based starts during initialization.
	Coord rsaRestartProb = 0.5;    // probability that a main-loop restart uses a density-based start.

	Params()
		: eta(1e-9), shrinkBase(0.02), shrinkMax(0.08), shrinkStep(0.02),
		alphaBase(0.2), alphaMax(0.6), alphaFailStep(0.02), globalAlphaScale(0.6),
		globalPerturbProb(0.5), perturbAttempts(8), kappa(0.05), mixDuration(2.0), segDuration(8.0),
		eventPerCircle(40), maxGrowthSegments(24), stallLimit(3), restartLimit(30),
		gapRestartLimit(30), zeroEventLimit(64), timeMarginMs(100), acceptTol(1e-6), boundTol(1e-9),
		reportSink(1e-13), sumtLambdaInit(1e6), sumtLambdaFactor(10.0), sumtRounds(10),
		sumtInnerIter(60), sumtGradTol(1e-13), exactMaxCircles(40), contactTol(1e-6), contactIter(6) {}
};

// Reject negative or non-finite contact-threshold coefficients and invalid tier settings.
inline bool isValidContactParams(const Params& pr) {
	if (!std::isfinite(pr.contactTol) || !(pr.contactTol > 0.0)) { return false; }
	if (!std::isfinite(pr.contactTolMax) || pr.contactTolMax < 0.0) { return false; }
	if (!std::isfinite(pr.contactTolFactor) || !(pr.contactTolFactor > 1.0)) { return false; }
	if (pr.contactTolMaxTries < 0) { return false; }
	if (pr.contactAdaptiveMinCircles < 0) { return false; }
	if (!std::isfinite(pr.contactTolRelMax) || pr.contactTolRelMax < 0.0) { return false; }
	if (!std::isfinite(pr.contactTolRelMaxLarge) || pr.contactTolRelMaxLarge < 0.0) { return false; }
	if (pr.contactRelativeSplit < 0) { return false; }
	if (pr.contactRelativeSplit > 0) {
		if (!(pr.contactTolRelMaxLarge > 0.0)) { return false; }
		if (pr.contactRelativeSplit <= pr.contactAdaptiveMinCircles) { return false; }
	}
	return true;
}

// Choose the size tier once per solve and write the effective switch and relative coefficient back.
inline void resolveContactStrategy(int circleNum, Params& pr) {
	if (!pr.useAdaptiveContactTol || circleNum < pr.contactAdaptiveMinCircles) {
		pr.useAdaptiveContactTol = false;
	} else if (pr.contactRelativeSplit > 0 && circleNum >= pr.contactRelativeSplit) {
		pr.contactTolRelMax = pr.contactTolRelMaxLarge;
	}
	pr.contactRelativeSplit = 0;
}

// P2 neighbour-list maintenance shared by the two-stage fixed-scale optimizer and the SUMT
// fine stage.  `lists[i]` holds the pairs j < i within `cutoff` at the snapshot `base`.
// An omitted pair had distance >= cutoff at build time; after a maximum displacement D it can
// overlap at current scale s only if cutoff - 2D < 2 * maxRadius * s (because the normalized
// radius is at most maxRadius <= 1, so (a_i + a_j) s <= 2 maxRadius s).  The guard rebuilds the
// list before that inequality can be violated, up to `rebuildLimit` times, and then falls back
// to all pairs j < i.
struct NeighborState {
	std::vector<std::vector<int>> lists;
	std::vector<Coord> base; // packed centers at the last rebuild (first 2n entries).
	Coord dCut;
	Coord fraction;
	Coord cutoff;    // dCut * scale at the last rebuild.
	Coord maxRadius; // max a_i.
	int rebuilds;
	int rebuildLimit;
	bool full;       // true: enumerate every pair j < i.

	NeighborState()
		: dCut(4.0), fraction(0.5), cutoff(0.0), maxRadius(1.0), rebuilds(0), rebuildLimit(0), full(true) {}
};

inline void buildNeighborListsAt(const std::vector<Coord>& x, int n, Coord cutoff,
	std::vector<std::vector<int>>& lists)
{
	lists.assign(static_cast<size_t>(n), std::vector<int>());
	if (!(cutoff > 0.0)) { return; }
	const Coord cutoff2 = cutoff * cutoff;
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < i; ++j) {
			const Coord dx = x[2 * i] - x[2 * j];
			const Coord dy = x[2 * i + 1] - x[2 * j + 1];
			if (dx * dx + dy * dy < cutoff2) { lists[i].push_back(j); }
		}
	}
}

inline void initNeighborState(NeighborState& state, const std::vector<Coord>& x, int n,
	const std::vector<Coord>& a, Coord scale, Coord dCut, int rebuildLimit, Coord fraction)
{
	state.dCut = dCut;
	state.fraction = max2(0.0, min2(1.0, fraction));
	state.rebuildLimit = max2(0, rebuildLimit);
	state.rebuilds = 0;
	state.maxRadius = 0.0;
	for (size_t k = 0; k < a.size(); ++k) { state.maxRadius = max2(state.maxRadius, a[k]); }
	if (!(dCut > 0.0) || !(scale > 0.0) || n <= 1 || static_cast<int>(x.size()) < 2 * n) {
		state.full = true;
		state.lists.clear();
		state.base.clear();
		state.cutoff = 0.0;
		return;
	}
	state.full = false;
	state.base.assign(x.begin(), x.begin() + 2 * n);
	state.cutoff = dCut * scale;
	buildNeighborListsAt(x, n, state.cutoff, state.lists);
}

// Rebuild at the current state; returns false (and switches to full pairs) once the rebuild
// budget is exhausted or the state is not valid for a new list.
inline bool rebuildNeighborState(NeighborState& state, const std::vector<Coord>& x, int n,
	Coord scale)
{
	if (state.full) { return false; }
	if (state.rebuilds >= state.rebuildLimit || !(scale > 0.0) || !std::isfinite(scale)
		|| !(state.dCut > 0.0) || static_cast<int>(x.size()) < 2 * n) {
		state.full = true;
		state.lists.clear();
		state.base.clear();
		state.cutoff = 0.0;
		return false;
	}
	++state.rebuilds;
	state.base.assign(x.begin(), x.begin() + 2 * n);
	state.cutoff = state.dCut * scale;
	buildNeighborListsAt(x, n, state.cutoff, state.lists);
	return true;
}

// Check the stale-list guard before evaluating a point.  A rebuild happens before the current
// point is evaluated, so every evaluation stays exact for the full objective.
inline void ensureNeighborState(NeighborState& state, const std::vector<Coord>& x, int n,
	Coord scale)
{
	if (state.full) { return; }
	if (!(scale > 0.0) || !std::isfinite(scale) || state.base.empty()) { return; }
	Coord disp2 = 0.0;
	for (int i = 0; i < n; ++i) {
		const Coord dx = x[2 * i] - state.base[2 * i];
		const Coord dy = x[2 * i + 1] - state.base[2 * i + 1];
		const Coord d2 = dx * dx + dy * dy;
		if (d2 > disp2) { disp2 = d2; }
	}
	const Coord slack = state.cutoff - 2.0 * state.maxRadius * scale;
	const bool stale = !(slack > 0.0) || 2.0 * std::sqrt(disp2) > state.fraction * slack;
	if (!stale) { return; }
	rebuildNeighborState(state, x, n, scale);
}

} // namespace common


// ------------------------------ geom : layout and feasibility checks -------------------------
namespace geom {

// maximum common scale supported by a center layout (eq. `s_cap` of docs/alg1.md).
Coord capScale(const common::Positions& p, const std::vector<Coord>& a) {
	const int n = static_cast<int>(a.size());
	Coord cap = common::Inf;
	for (int i = 0; i < n; ++i) {
		const Coord wall = common::min2(common::min2(p[i][0], 1.0 - p[i][0]), common::min2(p[i][1], 1.0 - p[i][1]));
		cap = common::min2(cap, wall / a[i]);
		for (int j = 0; j < i; ++j) {
			const Coord dx = p[i][0] - p[j][0];
			const Coord dy = p[i][1] - p[j][1];
			cap = common::min2(cap, std::sqrt(dx * dx + dy * dy) / (a[i] + a[j]));
		}
	}
	return cap;
}

// Distance from a point to the closest wall.
Coord wallClearance(const Coord2d& p) {
	return common::min2(common::min2(p[0], 1.0 - p[0]), common::min2(p[1], 1.0 - p[1]));
}

// Clearance of a destination, optionally ignoring the circle being moved.
Coord clearance(const Coord2d& q, const common::Layout& layout,
	const std::vector<Coord>& a, int ignored, const std::vector<int>& placed)
{
	Coord gap = wallClearance(q);
	for (int j : placed) {
		if (j == ignored) { continue; }
		gap = common::min2(gap, std::hypot(q[0] - layout.p[j][0], q[1] - layout.p[j][1]) - a[j] * layout.s);
	}
	return gap;
}

bool jumpToGap(common::Layout& shrunk, const common::Layout& current, const std::vector<Coord>& a,
	common::Rng& rng, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	std::vector<int> indices(n), contacts(n, 0);
	for (int i = 0; i < n; ++i) {
		if (restMilliSec() <= 0) { return false; }
		indices[i] = i;
		const Coord radius = a[i] * current.s;
		const Coord nearWall = 1.05 * radius;
		for (Coord x : current.p[i]) {
			contacts[i] += (x <= nearWall) + (1.0 - x <= nearWall);
		}
		for (int j = 0; j < i; ++j) {
			const Coord nearPair = 1.05 * (a[i] + a[j]) * current.s;
			const Coord dx = current.p[i][0] - current.p[j][0];
			const Coord dy = current.p[i][1] - current.p[j][1];
			if (dx * dx + dy * dy <= nearPair * nearPair) {
				++contacts[i];
				++contacts[j];
			}
		}
	}
	std::vector<int> ranked = indices;
	std::stable_sort(ranked.begin(), ranked.end(), [&](int i, int j) {
		if (contacts[i] != contacts[j]) { return contacts[i] > contacts[j]; }
		return a[i] < a[j];
	});
	const int randomCircle = rng.randomInt(n);
	if (n > 5) { ranked.resize(5); }
	if (std::find(ranked.begin(), ranked.end(), randomCircle) == ranked.end()) {
		ranked.push_back(randomCircle);
	}

	const int grid = 8 + static_cast<int>(common::min2(16.0, std::sqrt(static_cast<Coord>(n))));
	for (int i : ranked) {
		const Coord radius = a[i] * shrunk.s;
		const Coord inset = radius + 2e-10;
		Coord bestGap = radius + 1e-10;
		Coord2d destination = shrunk.p[i];
		for (int y = 0; y <= grid; ++y) {
			if (restMilliSec() <= 0) { return false; }
			for (int x = 0; x <= grid; ++x) {
				const Coord2d q = {{inset + (1.0 - 2.0 * inset) * x / grid,
					inset + (1.0 - 2.0 * inset) * y / grid}};
				const Coord dx = q[0] - shrunk.p[i][0];
				const Coord dy = q[1] - shrunk.p[i][1];
				if (dx * dx + dy * dy <= radius * radius) { continue; }
				const Coord gap = clearance(q, shrunk, a, i, indices);
				if (gap >= bestGap) {
					bestGap = gap;
					destination = q;
				}
			}
		}
		if (destination == shrunk.p[i]) { continue; }
		const Coord2d original = shrunk.p[i];
		shrunk.p[i] = destination;
		if (capScale(shrunk.p, a) >= shrunk.s) { return true; }
		shrunk.p[i] = original;
	}
	return false;
}

// upper bound of the common scale given by the container area and by the largest circle.
Coord scaleUpperBound(const std::vector<Coord>& a) {
	Coord sumSq = 0.0;
	Coord maxA = 0.0;
	for (size_t i = 0; i < a.size(); ++i) {
		sumSq += a[i] * a[i];
		maxA = common::max2(maxA, a[i]);
	}
	return common::min2(0.5 / maxA, 1.0 / std::sqrt(common::Pi * sumSq));
}

// a single row of circles, which is feasible for any positive radii.
common::Layout rowLayout(const std::vector<Coord>& a, common::Rng& rng, bool shuffle) {
	const int n = static_cast<int>(a.size());
	std::vector<int> ord(n);
	Coord sum = 0.0;
	for (int i = 0; i < n; ++i) {
		ord[i] = i;
		sum += a[i];
	}
	if (shuffle) {
		for (int i = n - 1; i > 0; --i) {
			const int k = rng.randomInt(i + 1);
			const int t = ord[i];
			ord[i] = ord[k];
			ord[k] = t;
		}
	}
	const Coord s = 0.95 / (2.0 * sum);
	const Coord gap = 0.05 / (n + 1);
	common::Positions p(n);
	Coord x = gap;
	for (int k = 0; k < n; ++k) {
		const int c = ord[k];
		p[c][0] = x + a[c] * s;
		p[c][1] = 0.5;
		x += 2.0 * a[c] * s + gap;
	}
	return common::Layout(p, s);
}

// Place larger circles first and reduce the scale when sampled positions run out.
common::Layout restartLayout(const std::vector<Coord>& a, common::Rng& rng,
	Coord scale, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	std::vector<int> order(n);
	for (int i = 0; i < n; ++i) { order[i] = i; }
	std::stable_sort(order.begin(), order.end(), [&](int i, int j) { return a[i] > a[j]; });
	common::Layout layout(common::Positions(n), scale);
	std::vector<int> placed;
	for (int trial = 0; trial < 6 && restMilliSec() > 0; ++trial) {
		placed.clear();
		for (int i : order) {
			if (restMilliSec() <= 0) { return rowLayout(a, rng, true); }
			const Coord inset = a[i] * layout.s + 1e-10;
			for (int sample = 0; sample < 64; ++sample) {
				const Coord2d q = {{rng.randomIn(inset, 1.0 - inset), rng.randomIn(inset, 1.0 - inset)}};
				if (clearance(q, layout, a, i, placed) >= a[i] * layout.s + 1e-12) {
					layout.p[i] = q;
					placed.push_back(i);
					break;
				}
			}
			if (placed.empty() || placed.back() != i) { break; }
		}
		if (placed.size() == a.size() && capScale(layout.p, a) >= layout.s) { return layout; }
		layout.s *= 0.85;
	}
	return rowLayout(a, rng, true);
}

// P2 (paper 2 section 3.3 / paper 3 section f): common scale for a target packing fraction
// phi = pi s^2 sum a_i^2, in the unit-square model.  The paper's circular-container estimate
// R0 = sqrt(N / 0.85) is not used here.
Coord densityScale(const std::vector<Coord>& a, Coord density) {
	if (!(density > 0.0) || !std::isfinite(density)) { return 0.0; }
	const Coord phi = common::min2(1.0, density);
	Coord sumSq = 0.0;
	for (size_t i = 0; i < a.size(); ++i) { sumSq += a[i] * a[i]; }
	if (!(sumSq > 0.0)) { return 0.0; }
	return std::sqrt(phi / (common::Pi * sumSq));
}

// Random sequential adsorption (RSA) at a fixed scale: place circles from largest to smallest,
// sampling a uniform center inside the wall margins and rejecting overlapping samples.  Returns
// false when any circle exhausts `attemptsPerCircle` samples or the time budget runs out.
bool rsaLayout(const std::vector<Coord>& a, common::Rng& rng, Coord scale, int attemptsPerCircle,
	const TimeLeft& restMilliSec, common::Layout& out)
{
	const int n = static_cast<int>(a.size());
	if (n <= 0 || !(scale > 0.0) || !std::isfinite(scale)) { return false; }
	std::vector<int> order(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) { order[i] = i; }
	std::stable_sort(order.begin(), order.end(), [&](int i, int j) { return a[i] > a[j]; });
	const int attempts = common::max2(1, attemptsPerCircle);
	common::Layout layout(common::Positions(static_cast<size_t>(n)), scale);
	std::vector<int> placed;
	placed.reserve(static_cast<size_t>(n));
	for (int i : order) {
		if (restMilliSec() <= 0) { return false; }
		const Coord radius = a[i] * scale;
		if (!(2.0 * radius < 1.0)) { return false; }
		const Coord inset = radius + 1e-10;
		bool found = false;
		for (int sample = 0; sample < attempts; ++sample) {
			if ((sample & 31) == 0 && restMilliSec() <= 0) { return false; }
			const Coord2d q = {{rng.randomIn(inset, 1.0 - inset), rng.randomIn(inset, 1.0 - inset)}};
			if (clearance(q, layout, a, i, placed) >= radius + 1e-12) {
				layout.p[i] = q;
				placed.push_back(i);
				found = true;
				break;
			}
		}
		if (!found) { return false; }
	}
	out = layout;
	return true;
}

// P2: uniformly random centers inside the wall-valid box at `scale`; overlaps are allowed, as in
// paper 2's RandomPacking(R0).  Callers relax the layout and price it with capScale.
common::Layout randomPackingLayout(const std::vector<Coord>& a, common::Rng& rng, Coord scale) {
	const int n = static_cast<int>(a.size());
	common::Positions p(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) {
		const Coord r = a[i] * scale;
		if (r < 0.5) {
			p[i][0] = rng.randomIn(r, 1.0 - r);
			p[i][1] = rng.randomIn(r, 1.0 - r);
		} else {
			p[i][0] = 0.5;
			p[i][1] = 0.5;
		}
	}
	return common::Layout(p, scale);
}

// tightest feasible scale of a given center layout (used to keep the best feasible snapshot).
common::Layout tighten(const common::Layout& l, const std::vector<Coord>& a, Coord eta) {
	common::Layout r = l;
	const Coord cap = capScale(l.p, a);
	if (cap > 0.0) { r.s = (1.0 - eta) * cap; }
	return r;
}

} // namespace geom


// ------------------------------ linesearch : Hager-Zhang approximate Wolfe --------------------
// P2 (paper 1 section 4.2, paper 2 section 3.2).  Both independent L-BFGS solvers (fixed-scale
// energy and SUMT) use the approximate Wolfe line search of Hager & Zhang (2005):
//
//   f(x + alpha d) <= f(x) + eps_k + delta * alpha * g(x)^T d
//   sigma * lambda0 <= g(x + alpha d)^T d <= (2 delta - 1) * lambda0,
//
// where lambda0 = g(x)^T d < 0, eps_k = 8 eps_machine |f(x)|, 0 < delta < 1/2 and
// delta < sigma < 1.  The second inequality
// allows a small positive directional derivative, which is what makes the line search accurate
// enough for the 1e-13 gradient tolerance on flat/ill-conditioned contact landscapes.  Iterates
// that do not bracket a minimum are expanded with a secant estimate capped by `hzExpandFactor`;
// a bracketed interval is narrowed by safeguarded cubic Hermite interpolation.  Invalid trial
// points (for example a non-positive common scale) are treated as an upper bracket bound.
namespace linesearch {

template <typename Eval>
bool hagerZhang(const std::vector<Coord>& x, const std::vector<Coord>& d,
	const std::vector<Coord>& g0, Coord f0, Eval&& eval,
	const common::Params& pr, const TimeLeft& restMilliSec,
	std::vector<Coord>& xOut, std::vector<Coord>& gOut, Coord& fOut, Coord& alphaOut)
{
	const int dim = static_cast<int>(x.size());
	if (dim == 0 || static_cast<int>(d.size()) != dim
		|| static_cast<int>(g0.size()) != dim) { return false; }
	auto dot = [&](const std::vector<Coord>& u, const std::vector<Coord>& v) {
		Coord z = 0.0;
		for (int k = 0; k < dim; ++k) { z += u[k] * v[k]; }
		return z;
	};
	const Coord lambda0 = dot(g0, d);
	if (!(lambda0 < 0.0) || !std::isfinite(lambda0)) { return false; }
	Coord delta = pr.hzDelta;
	if (!std::isfinite(delta)) { delta = 0.1; }
	delta = common::max2(1e-6, common::min2(0.499, delta));
	Coord sigma = pr.hzSigma;
	if (!std::isfinite(sigma)) { sigma = 0.9; }
	sigma = common::max2(delta + 1e-6, common::min2(0.999, sigma));
	const Coord lowerCurv = sigma * lambda0; // negative
	const Coord upperCurv = (2.0 * delta - 1.0) * lambda0; // positive for delta < 1/2
	Coord maxExpand = pr.hzExpandFactor;
	if (!std::isfinite(maxExpand) || maxExpand < 1.0) { maxExpand = 5.0; }
	const int maxEval = (pr.hzMaxEvals > 0) ? pr.hzMaxEvals : 40;
	// Inexact-value tolerance of the approximate Wolfe condition (Hager & Zhang's eps_k):
	// near a flat minimum the true decrease can fall below one ULP of `f0`, so a strict test
	// would reject every trial and burn the whole line-search budget.  A few ULPs of `f0`
	// keep the line search moving while the gradient check governs convergence.
	const Coord valueEps = 8.0 * std::numeric_limits<Coord>::epsilon() * std::fabs(f0);

	std::vector<Coord> gTrial(static_cast<size_t>(dim));
	std::vector<Coord> xTrial(static_cast<size_t>(dim));
	xOut.assign(static_cast<size_t>(dim), 0.0);
	gOut.assign(static_cast<size_t>(dim), 0.0);
	bool hasBest = false;
	Coord bestAlpha = 0.0;
	Coord bestPhi = 0.0;
	Coord bestValue = f0;
	std::vector<Coord> bestX(static_cast<size_t>(dim)), bestG(static_cast<size_t>(dim));

	auto evaluate = [&](Coord alpha, Coord& phi, Coord& lam, Coord& val) -> bool {
		for (int k = 0; k < dim; ++k) { xTrial[k] = x[k] + alpha * d[k]; }
		val = eval(xTrial, gTrial);
		if (!std::isfinite(val)) { return false; }
		lam = dot(gTrial, d);
		if (!std::isfinite(lam)) { return false; }
		phi = val - f0;
		return true;
	};

	Coord lo = 0.0, phiLo = 0.0, lamLo = lambda0;
	Coord hi = 0.0, phiHi = 0.0, lamHi = 0.0;
	bool hasHi = false;
	bool hiValid = true;
	Coord alpha = 1.0;
	int evals = 0;

	while (evals < maxEval && restMilliSec() > 0) {
		++evals;
		Coord phi = 0.0, lam = lambda0, val = f0;
		const bool ok = evaluate(alpha, phi, lam, val);
		if (ok) {
			// Compare with the approximate Wolfe decrease tolerance `valueEps`; this also keeps
			// sub-ULP decreases near convergence acceptable, like the original `<=` Armijo test.
			const bool decrease = val <= f0 + valueEps + delta * alpha * lambda0;
			if (decrease && (!hasBest || phi < bestPhi)) {
				hasBest = true;
				bestAlpha = alpha;
				bestPhi = phi;
				bestValue = val;
				bestX = xTrial;
				bestG = gTrial;
			}
			const bool satisfied = decrease && lam >= lowerCurv && lam <= upperCurv;
			if (satisfied) {
				xOut = xTrial;
				gOut = gTrial;
				fOut = val;
				alphaOut = alpha;
				return true;
			}
			if (!hasHi) {
				const bool bracket = !decrease || lam > upperCurv;
				if (bracket) {
					hi = alpha;
					phiHi = phi;
					lamHi = lam;
					hasHi = true;
					hiValid = true;
				} else {
					// Enough decrease but the directional derivative is still too negative:
					// expand past alpha using the secant of lambda, capped at maxExpand.
					const Coord oldLo = lo;
					const Coord oldLam = lamLo;
					lo = alpha;
					phiLo = phi;
					lamLo = lam;
					Coord ratio = maxExpand;
					const Coord denom = lam - oldLam;
					if (denom > 0.0 && lam < 0.0) {
						ratio = -lam / denom;
						if (!std::isfinite(ratio) || ratio <= 0.0) { ratio = maxExpand; }
					}
					if (ratio < 1.0) { ratio = 1.0; }
					if (ratio > maxExpand) { ratio = maxExpand; }
					alpha = lo + (lo - oldLo) * ratio;
					if (!(alpha > lo) || !std::isfinite(alpha) || alpha > 1e12) { break; }
					continue;
				}
			} else {
				// Update the bracket using the current interior point.
				if (!decrease || phi > phiLo || lam > upperCurv) {
					hi = alpha;
					phiHi = phi;
					lamHi = lam;
					hiValid = true;
				} else {
					lo = alpha;
					phiLo = phi;
					lamLo = lam;
				}
			}
		} else {
			// Invalid trial (non-positive scale or non-finite objective): upper bound.
			if (!hasHi) {
				hi = alpha;
				hasHi = true;
				hiValid = false;
			} else if (alpha > lo && alpha < hi) {
				hi = alpha;
				hiValid = false;
			} else {
				break;
			}
		}

		if (hasHi) {
			const Coord width = hi - lo;
			if (!(width > 1e-14 * (1.0 + std::fabs(lo) + std::fabs(hi)))) { break; }
			Coord next = 0.5 * (lo + hi);
			if (hiValid) {
				const Coord d1 = lamLo + lamHi - 3.0 * (phiHi - phiLo) / width;
				const Coord disc = d1 * d1 - lamLo * lamHi;
				if (disc >= 0.0) {
					const Coord sqrtDisc = std::sqrt(disc);
					const Coord denom = lamHi - lamLo + 2.0 * sqrtDisc;
					if (denom != 0.0) {
						const Coord theta = (lamHi + sqrtDisc - d1) / denom;
						const Coord candidate = hi - width * theta;
						if (std::isfinite(candidate) && candidate > lo && candidate < hi) {
							next = candidate;
						}
					}
				}
				if (!(next > lo + 1e-3 * width && next < hi - 1e-3 * width)) {
					next = 0.5 * (lo + hi);
				}
			}
			alpha = next;
		}
	}
	if (!hasBest) { return false; }
	xOut = bestX;
	gOut = bestG;
	fOut = bestValue;
	alphaOut = bestAlpha;
	return true;
}

} // namespace linesearch


// ------------------------------ energy : overlap energy for mechanism C ----------------------
// Mechanism C of docs/alg1-paper-mechanisms.md needs the fixed-container overlap energy
//
//     E(P, s) = sum_{i<j} max(0, (a_i + a_j) s - ||p_i - p_j||)^2
//             + sum_i sum_w max(0, a_i s - h_{iw}(p_i))^2,
//
// where h_{iw} is the distance from centre i to wall w.  This is deliberately a self-contained
// implementation: it must not call the SUMT penalty in `namespace fit` (mechanism A), and the
// penalty must not call it either.  Keeping the two formulations separate means that changing one
// cannot silently change the other; only the mathematical definition is shared.
namespace energy {

namespace detail {

Coord overlapEnergyImpl(const common::Positions& p, const std::vector<Coord>& a, Coord s,
	std::vector<Coord>* grad, const std::vector<std::vector<int>>* neighbors = nullptr)
{
	const int n = static_cast<int>(a.size());
	if (grad != nullptr) { grad->assign(static_cast<size_t>(2 * n), 0.0); }
	Coord e = 0.0;
	auto addPair = [&](int i, int j) {
		const Coord dx = p[i][0] - p[j][0];
		const Coord dy = p[i][1] - p[j][1];
		const Coord dist = std::hypot(dx, dy);
		const Coord overlap = (a[i] + a[j]) * s - dist;
		if (overlap > 0.0) {
			e += overlap * overlap;
			if (grad != nullptr) {
				const Coord ux = (dist > 0.0) ? (dx / dist) : 1.0;
				const Coord uy = (dist > 0.0) ? (dy / dist) : 0.0;
				const Coord k = 2.0 * overlap;
				(*grad)[2 * i] -= k * ux;
				(*grad)[2 * i + 1] -= k * uy;
				(*grad)[2 * j] += k * ux;
				(*grad)[2 * j + 1] += k * uy;
			}
		}
	};
	for (int i = 0; i < n; ++i) {
		const Coord r = a[i] * s;
		const Coord gaps[4] = { p[i][0], 1.0 - p[i][0], p[i][1], 1.0 - p[i][1] };
		for (int w = 0; w < 4; ++w) {
			const Coord overlap = r - gaps[w];
			if (overlap > 0.0) {
				e += overlap * overlap;
				if (grad != nullptr) {
					// wall overlaps: left/bottom reduce with the coordinate, right/top increase.
					const int axis = w >> 1;
					const Coord sign = (w == 0 || w == 2) ? -2.0 : 2.0;
					(*grad)[2 * i + axis] += sign * overlap;
				}
			}
		}
		if (neighbors != nullptr) {
			for (size_t k = 0; k < (*neighbors)[i].size(); ++k) {
				addPair(i, (*neighbors)[i][k]);
			}
		} else {
			for (int j = 0; j < i; ++j) { addPair(i, j); }
		}
	}
	return e;
}

} // namespace detail

Coord overlapEnergy(const common::Positions& p, const std::vector<Coord>& a, Coord s) {
	return detail::overlapEnergyImpl(p, a, s, nullptr);
}

// value and gradient of E at a fixed scale; the gradient is with respect to every centre
// coordinate, in the order x_0, y_0, x_1, y_1, ...
Coord overlapEnergyAndGradient(const common::Positions& p, const std::vector<Coord>& a, Coord s,
	std::vector<Coord>& grad, const std::vector<std::vector<int>>* neighbors = nullptr)
{
	return detail::overlapEnergyImpl(p, a, s, &grad, neighbors);
}

// Self-contained L-BFGS for the fixed-container energy.  It deliberately keeps its own history
// instead of calling the SUMT solver in `namespace fit`.  P2 adds the Hager-Zhang line search
// (`useHagerZhangLineSearch`) and a displacement-maintained neighbour list (`adjState`).
Coord minimizeOverlap(common::Positions& p, const std::vector<Coord>& a, Coord s,
	const TimeLeft& restMilliSec, int maxIter, Coord gradTol, const common::Params& pr,
	common::NeighborState* adjState = nullptr)
{
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n;
	if (dim == 0) { return 0.0; }

	std::vector<Coord> x(static_cast<size_t>(dim));
	for (int i = 0; i < n; ++i) {
		x[2 * i] = p[i][0];
		x[2 * i + 1] = p[i][1];
	}
	auto positionsOf = [&](const std::vector<Coord>& v) {
		common::Positions q(static_cast<size_t>(n));
		for (int i = 0; i < n; ++i) {
			q[i][0] = v[2 * i];
			q[i][1] = v[2 * i + 1];
		}
		return q;
	};
	auto eval = [&](const std::vector<Coord>& v, std::vector<Coord>& g) {
		if (adjState != nullptr && pr.useNeighborMaintenance) {
			common::ensureNeighborState(*adjState, v, n, s);
		}
		const std::vector<std::vector<int>>* lists =
			(adjState != nullptr && !adjState->full) ? &adjState->lists : nullptr;
		common::Positions q = positionsOf(v);
		return overlapEnergyAndGradient(q, a, s, g, lists);
	};
	auto dot = [&](const std::vector<Coord>& u, const std::vector<Coord>& v) {
		Coord z = 0.0;
		for (int k = 0; k < dim; ++k) { z += u[k] * v[k]; }
		return z;
	};
	auto maxAbs = [&](const std::vector<Coord>& v) {
		Coord z = 0.0;
		for (int k = 0; k < dim; ++k) { z = common::max2(z, std::fabs(v[k])); }
		return z;
	};

	std::vector<Coord> g(static_cast<size_t>(dim)), gNew(static_cast<size_t>(dim));
	std::vector<Coord> xNew(static_cast<size_t>(dim)), d(static_cast<size_t>(dim));
	std::vector<Coord> q(static_cast<size_t>(dim)), tmp(static_cast<size_t>(dim));
	std::vector<std::vector<Coord>> sHist, yHist;
	std::vector<Coord> rhoHist;
	const int memory = 8;

	Coord value = eval(x, g);
	for (int iter = 0; iter < maxIter && restMilliSec() > 0; ++iter) {
		if (maxAbs(g) <= gradTol) { break; }

		// two-loop recursion for the L-BFGS direction
		const int m = static_cast<int>(sHist.size());
		std::vector<Coord> alpha(static_cast<size_t>(m), 0.0);
		q = g;
		for (int k = m - 1; k >= 0; --k) {
			alpha[k] = rhoHist[k] * dot(sHist[k], q);
			for (int idx = 0; idx < dim; ++idx) { q[idx] -= alpha[k] * yHist[k][idx]; }
		}
		Coord gamma = 1.0;
		if (m > 0) {
			const Coord yy = dot(yHist[m - 1], yHist[m - 1]);
			if (yy > 0.0) { gamma = dot(sHist[m - 1], yHist[m - 1]) / yy; }
		}
		for (int idx = 0; idx < dim; ++idx) { tmp[idx] = gamma * q[idx]; }
		for (int k = 0; k < m; ++k) {
			const Coord beta = rhoHist[k] * dot(yHist[k], tmp);
			for (int idx = 0; idx < dim; ++idx) {
				tmp[idx] += sHist[k][idx] * (alpha[k] - beta);
			}
		}
		for (int idx = 0; idx < dim; ++idx) { d[idx] = -tmp[idx]; }
		Coord dg = dot(d, g);
		if (!(dg < 0.0)) {
			for (int idx = 0; idx < dim; ++idx) { d[idx] = -g[idx]; }
			dg = dot(d, g);
			sHist.clear();
			yHist.clear();
			rhoHist.clear();
		}

		Coord step = 1.0;
		Coord trialValue = value;
		bool accepted = false;
		if (pr.useHagerZhangLineSearch) {
			accepted = linesearch::hagerZhang(x, d, g, value, eval, pr, restMilliSec,
				xNew, gNew, trialValue, step);
		} else {
			// Legacy Armijo backtracking; a step that only repeats the current energy is not useful.
			for (int ls = 0; ls < 24 && restMilliSec() > 0; ++ls) {
				for (int idx = 0; idx < dim; ++idx) { xNew[idx] = x[idx] + step * d[idx]; }
				trialValue = eval(xNew, gNew);
				if (trialValue < value + 1e-4 * step * dg) {
					accepted = true;
					break;
				}
				step *= 0.5;
			}
		}
		if (!accepted) { break; }

		std::vector<Coord> sVec(static_cast<size_t>(dim)), yVec(static_cast<size_t>(dim));
		for (int idx = 0; idx < dim; ++idx) {
			sVec[idx] = xNew[idx] - x[idx];
			yVec[idx] = gNew[idx] - g[idx];
		}
		const Coord sy = dot(sVec, yVec);
		if (sy > 1e-16) {
			if (static_cast<int>(sHist.size()) == memory) {
				sHist.erase(sHist.begin());
				yHist.erase(yHist.begin());
				rhoHist.erase(rhoHist.begin());
			}
			sHist.push_back(sVec);
			yHist.push_back(yVec);
			rhoHist.push_back(1.0 / sy);
		} else {
			sHist.clear();
			yHist.clear();
			rhoHist.clear();
		}

		x = xNew;
		g = gNew;
		value = trialValue;
	}
	for (int i = 0; i < n; ++i) {
		p[i][0] = x[2 * i];
		p[i][1] = x[2 * i + 1];
	}
	return value;
}

// Pack centers into the layout used by the neighbour-list helpers.
std::vector<Coord> packPositions(const common::Positions& p) {
	std::vector<Coord> x(p.size() * 2);
	for (size_t i = 0; i < p.size(); ++i) {
		x[2 * i] = p[i][0];
		x[2 * i + 1] = p[i][1];
	}
	return x;
}

// Mechanism B (paper 2 section 3.2): first run L-BFGS on the full pair energy with a coarse
// gradient tolerance, then rebuild a neighbour list, and refine with that list plus all wall
// terms at high tolerance.  The cut-off is `dCut * s`; all wall terms are always kept.  P2
// maintains the list against displacement (and scale growth is absent at fixed s): whenever the
// circles move far enough that the 2 * s slack of the dCut = 4 cutoff could be exhausted, the
// list is rebuilt in place, up to `twoStageAdjRebuildLimit` times, then full pairs are used.
// Every stage is followed by a full-energy recheck as a safety net.
Coord minimizeOverlapTwoStage(common::Positions& p, const std::vector<Coord>& a, Coord s,
	const TimeLeft& restMilliSec, int maxIter, Coord coarseGradTol, Coord fineGradTol, Coord dCut,
	const common::Params& pr)
{
	const int n = static_cast<int>(a.size());
	const Coord coarseValue = minimizeOverlap(p, a, s, restMilliSec, maxIter, coarseGradTol, pr);
	if (restMilliSec() <= 0) { return coarseValue; }

	common::Positions coarse = p;
	const int rebuildLimit = common::max2(0, pr.twoStageAdjRebuildLimit);
	common::NeighborState state;
	std::vector<Coord> packed = packPositions(p);
	common::initNeighborState(state, packed, n, a, s, dCut, rebuildLimit,
		pr.twoStageAdjMarginFraction);
	Coord fineValue = coarseValue;
	bool haveFine = false;
	for (int guard = 0; guard <= rebuildLimit + 1 && restMilliSec() > 0; ++guard) {
		const Coord neighborValue = minimizeOverlap(p, a, s, restMilliSec, maxIter, fineGradTol, pr,
			state.full ? nullptr : &state);
		if (state.full) {
			fineValue = overlapEnergy(p, a, s);
			haveFine = true;
			break;
		}
		const Coord fullValue = overlapEnergy(p, a, s);
		const Coord eps = 1e-28 * common::max2(1.0, std::fabs(neighborValue));
		if (!(fullValue > neighborValue + eps)) {
			fineValue = fullValue;
			haveFine = true;
			break;
		}
		// The list missed an overlapping pair (normally impossible with the guard, but kept as
		// a safety net): rebuild at the current positions and retry while budget remains.
		packed = packPositions(p);
		if (!common::rebuildNeighborState(state, packed, n, s)) { break; }
	}
	if (!haveFine) {
		if (restMilliSec() > 0) {
			fineValue = minimizeOverlap(p, a, s, restMilliSec, maxIter, fineGradTol, pr);
		} else {
			fineValue = overlapEnergy(p, a, s);
		}
	}
	if (fineValue > coarseValue) {
		p.swap(coarse);
		return coarseValue;
	}
	return fineValue;
}

// Sequential Random Perturbation (mechanism D, paper 1 algorithm 3).  Each round applies a small
// uniform perturbation to every centre coordinate, followed by a few normalised gradient steps on
// the fixed-scale overlap energy.  `eta` is in the paper's unit-radius units and is scaled by `s`
// here.  The intermediate layouts deliberately have E > 0; the caller decides whether they are
// locally optimised, threshold-accepted or projected back to a feasible layout.
void sequentialRandomPerturb(common::Positions& p, const std::vector<Coord>& a, Coord s,
	Coord eta, int rounds, int gradSteps, Coord sigma, Coord beta,
	common::Rng& rng, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	if (n <= 0) { return; }
	std::vector<Coord> grad(static_cast<size_t>(2 * n), 0.0);
	Coord amp = eta * s;
	for (int round = 0; round < rounds && restMilliSec() > 0; ++round) {
		for (int i = 0; i < n; ++i) {
			p[i][0] += rng.randomIn(-amp, amp);
			p[i][1] += rng.randomIn(-amp, amp);
		}
		for (int step = 0; step < gradSteps && restMilliSec() > 0; ++step) {
			overlapEnergyAndGradient(p, a, s, grad);
			Coord norm2 = 0.0;
			for (size_t k = 0; k < grad.size(); ++k) { norm2 += grad[k] * grad[k]; }
			if (!(norm2 > 0.0)) { break; }
			const Coord coeff = sigma * amp / std::sqrt(norm2);
			for (int i = 0; i < n; ++i) {
				p[i][0] -= coeff * grad[2 * i];
				p[i][1] -= coeff * grad[2 * i + 1];
			}
		}
		amp *= beta;
	}
}

} // namespace energy


// ------------------------------ moves : void-based discrete operators ------------------------
// Mechanism E of docs/alg1-paper-mechanisms.md (Specht 2015): rebuild the contact graph, compute
// the empty circle (void) tangent to three objects analytically, and move circles into those
// voids.  Unlike `geom::jumpToGap`, which samples a grid, every destination here is an exact
// tangent position; swap and the cyclic shift change which circle sits in which pocket and are
// the only operators of the search that can change the contact topology directly.
namespace moves {

const Coord GapTol = 1e-6;      // two objects closer than this are in contact (unit-square units).
const Coord ClearTol = 1e-9;    // tolerance of the non-overlap test of a candidate void.
const Coord MinVoidRadius = 1e-7;
const Coord ResidualTol = 1e-7; // tangency residual accepted when a void is solved analytically.

struct Void {
	Coord2d c;
	Coord r;
};

// distance from a point to wall `w` (0 left, 1 right, 2 bottom, 3 top) inside the unit square.
inline Coord wallGap(const Coord2d& p, int w) {
	switch (w) {
	case 0: return p[0];
	case 1: return 1.0 - p[0];
	case 2: return p[1];
	default: return 1.0 - p[1];
	}
}

// frame in which wall `w` is the line u = 0, with v the coordinate along the wall.
inline void toWallFrame(int w, const Coord2d& p, Coord& u, Coord& v) {
	switch (w) {
	case 0: u = p[0]; v = p[1]; break;
	case 1: u = 1.0 - p[0]; v = p[1]; break;
	case 2: u = p[1]; v = p[0]; break;
	default: u = 1.0 - p[1]; v = p[0]; break;
	}
}
inline Coord2d fromWallFrame(int w, Coord u, Coord v) {
	Coord2d q;
	switch (w) {
	case 0: q = {{u, v}}; break;
	case 1: q = {{1.0 - u, v}}; break;
	case 2: q = {{v, u}}; break;
	default: q = {{v, 1.0 - u}}; break;
	}
	return q;
}

// corner `c` = (left/right wall bit 0) x (bottom/top wall bit 1), both as distances to the corner.
inline void toCornerFrame(int c, const Coord2d& p, Coord& u, Coord& v) {
	u = (c & 1) ? (1.0 - p[0]) : p[0];
	v = (c & 2) ? (1.0 - p[1]) : p[1];
}
inline Coord2d fromCornerFrame(int c, Coord u, Coord v) {
	Coord2d q;
	q[0] = (c & 1) ? (1.0 - u) : u;
	q[1] = (c & 2) ? (1.0 - v) : v;
	return q;
}

// real roots of A*x^2 + B*x + C = 0, larger first; returns the number of roots (0, 1 or 2).
int quadraticRoots(Coord A, Coord B, Coord C, Coord& r1, Coord& r2) {
	if (std::fabs(A) <= 1e-14) {
		if (std::fabs(B) <= 1e-30) { return 0; }
		r1 = r2 = -C / B;
		return 1;
	}
	const Coord disc = B * B - 4.0 * A * C;
	if (disc < 0.0) { return 0; }
	const Coord sq = std::sqrt(disc);
	r1 = (-B + sq) / (2.0 * A);
	r2 = (-B - sq) / (2.0 * A);
	if (r1 < r2) { const Coord t = r1; r1 = r2; r2 = t; }
	return 2;
}

// Solve for circles externally tangent to three circles on the same face boundary.
int tangentThree(const Coord2d& p1, Coord r1, const Coord2d& p2, Coord r2,
	const Coord2d& p3, Coord r3, std::array<Void, 2>& solutions)
{
	// subtract equation 1 from 2 and 3: two linear equations in (x, y, r).
	const Coord a11 = 2.0 * (p1[0] - p2[0]), a12 = 2.0 * (p1[1] - p2[1]), a13 = 2.0 * (r1 - r2);
	const Coord b1 = p1[0] * p1[0] - p2[0] * p2[0] + p1[1] * p1[1] - p2[1] * p2[1] - (r1 * r1 - r2 * r2);
	const Coord a21 = 2.0 * (p1[0] - p3[0]), a22 = 2.0 * (p1[1] - p3[1]), a23 = 2.0 * (r1 - r3);
	const Coord b2 = p1[0] * p1[0] - p3[0] * p3[0] + p1[1] * p1[1] - p3[1] * p3[1] - (r1 * r1 - r3 * r3);
	const Coord det = a11 * a22 - a12 * a21;
	if (!(std::fabs(det) > 1e-15)) { return 0; }
	// x = ax + bx*r, y = ay + by*r; substitute into |c - p1|^2 = (r + r1)^2.
	const Coord ax = (b1 * a22 - a12 * b2) / det;
	const Coord bx = (-a13 * a22 + a12 * a23) / det;
	const Coord ay = (a11 * b2 - b1 * a21) / det;
	const Coord by = (-a11 * a23 + a13 * a21) / det;
	const Coord dx0 = ax - p1[0], dy0 = ay - p1[1];
	const Coord A = bx * bx + by * by - 1.0;
	const Coord B = 2.0 * (dx0 * bx + dy0 * by - r1);
	const Coord C = dx0 * dx0 + dy0 * dy0 - r1 * r1;
	Coord rA = 0.0, rB = 0.0;
	const int roots = quadraticRoots(A, B, C, rA, rB);
	int count = 0;
	for (int k = 0; k < roots; ++k) {
		const Coord rr = (k == 0) ? rA : rB;
		if (!(rr > 0.0)) { continue; }
		const Coord cx = ax + bx * rr, cy = ay + by * rr;
		if (std::fabs(std::hypot(cx - p1[0], cy - p1[1]) - (rr + r1)) > ResidualTol) { continue; }
		if (std::fabs(std::hypot(cx - p2[0], cy - p2[1]) - (rr + r2)) > ResidualTol) { continue; }
		if (std::fabs(std::hypot(cx - p3[0], cy - p3[1]) - (rr + r3)) > ResidualTol) { continue; }
		solutions[count++] = Void{{{cx, cy}}, rr};
	}
	return count;
}

// circle externally tangent to two given circles and to wall `w` (the void radius r and the
// distance to the wall are the same unknown, which makes the system one square in the tangential
// coordinate t = v of the wall frame).
bool tangentTwoWall(const Coord2d& p1, Coord r1, const Coord2d& p2, Coord r2, int w,
	Coord2d& c, Coord& vr)
{
	Coord u1, v1, u2, v2;
	toWallFrame(w, p1, u1, v1);
	toWallFrame(w, p2, u2, v2);
	const Coord A1 = u1 + r1, A2 = u2 + r2;
	if (!(A1 > 0.0) || !(A2 > 0.0)) { return false; }
	// f_i(t) = [(t - v_i)^2 + u_i^2 - r_i^2] / (2 (u_i + r_i)); the void has f_1(t) = f_2(t).
	const Coord A = A2 - A1;
	const Coord B = -2.0 * v1 * A2 + 2.0 * v2 * A1;
	const Coord C = A2 * (v1 * v1 + u1 * u1 - r1 * r1) - A1 * (v2 * v2 + u2 * u2 - r2 * r2);
	Coord tA = 0.0, tB = 0.0;
	const int roots = quadraticRoots(A, B, C, tA, tB);
	Coord best = common::Inf;
	for (int k = 0; k < roots; ++k) {
		const Coord t = (k == 0) ? tA : tB;
		if (t < 0.0 || t > 1.0) { continue; }
		const Coord rr = ((t - v1) * (t - v1) + u1 * u1 - r1 * r1) / (2.0 * A1);
		if (!(rr > 0.0) || rr >= best) { continue; }
		const Coord2d q = fromWallFrame(w, rr, t);
		if (std::fabs(std::hypot(q[0] - p1[0], q[1] - p1[1]) - (rr + r1)) > ResidualTol) { continue; }
		if (std::fabs(std::hypot(q[0] - p2[0], q[1] - p2[1]) - (rr + r2)) > ResidualTol) { continue; }
		if (std::fabs(wallGap(q, w) - rr) > ResidualTol) { continue; }
		best = rr;
		c = q;
	}
	if (!(best < common::Inf)) { return false; }
	vr = best;
	return true;
}

// circle externally tangent to one given circle and to the two walls of corner `c`.
bool tangentCorner(const Coord2d& p, Coord r, int c, Coord2d& outC, Coord& vr)
{
	Coord u, v;
	toCornerFrame(c, p, u, v);
	// void centre (r, r) in the corner frame: (r - u)^2 + (r - v)^2 = (r + r)^2.
	const Coord s = u + v + r;
	const Coord disc = s * s - (u * u + v * v - r * r);
	if (disc < 0.0) { return false; }
	const Coord sq = std::sqrt(disc);
	for (int k = 0; k < 2; ++k) {
		const Coord rr = (k == 0) ? (s - sq) : (s + sq);
		if (!(rr > 0.0)) { continue; }
		const Coord2d q = fromCornerFrame(c, rr, rr);
		if (std::fabs(std::hypot(q[0] - p[0], q[1] - p[1]) - (rr + r)) > ResidualTol) { continue; }
		outC = q;
		vr = rr;
		return true;
	}
	return false;
}

// enumerate the empty circles of a layout: contacts are read at the layout's own scale (objects
// are tangent there), while the tangent geometry is solved with radii scaled to `sGeo` (the scale
// the moved layout has to stay feasible at).
void findVoids(const common::Layout& lay, const std::vector<Coord>& a, Coord sGeo, Coord contactTol,
	std::vector<Void>& voids, const TimeLeft& restMilliSec)
{
	struct HalfEdge {
		int from;
		int to;
		Coord angle;
		int next = -1;
		bool visited = false;
	};
	const int n = static_cast<int>(a.size());
	std::vector<Coord> r(static_cast<size_t>(n));
	std::vector<HalfEdge> edges;
	std::vector<std::vector<int>> outgoing(static_cast<size_t>(n));
	std::vector<std::array<bool, 4>> wall(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) {
		if (restMilliSec() <= 0) { return; }
		r[i] = a[i] * sGeo;
		for (int j = 0; j < i; ++j) {
			const Coord dx = lay.p[i][0] - lay.p[j][0];
			const Coord dy = lay.p[i][1] - lay.p[j][1];
			if (std::hypot(dx, dy) - (a[i] + a[j]) * lay.s <= contactTol) {
				const int edge = static_cast<int>(edges.size());
				outgoing[i].push_back(edge);
				outgoing[j].push_back(edge + 1);
				edges.push_back({i, j, std::atan2(-dy, -dx)});
				edges.push_back({j, i, std::atan2(dy, dx)});
			}
		}
		for (int w = 0; w < 4; ++w) {
			wall[i][w] = wallGap(lay.p[i], w) - a[i] * lay.s <= contactTol;
		}
	}
	auto addVoid = [&](const Coord2d& cc, Coord rr) {
		if (!(rr > MinVoidRadius)) { return; }
		if (cc[0] - rr < -ClearTol || 1.0 - cc[0] - rr < -ClearTol
			|| cc[1] - rr < -ClearTol || 1.0 - cc[1] - rr < -ClearTol) { return; }
		for (int k = 0; k < n; ++k) {
			if (std::hypot(cc[0] - lay.p[k][0], cc[1] - lay.p[k][1]) - (rr + r[k]) < -ClearTol) { return; }
		}
		for (size_t k = 0; k < voids.size(); ++k) {
			if (std::hypot(cc[0] - voids[k].c[0], cc[1] - voids[k].c[1]) < 1e-7
				&& std::fabs(rr - voids[k].r) < 1e-7) { return; }
		}
		Void v; v.c = cc; v.r = rr;
	voids.push_back(v);
	};
	// Follow the clockwise predecessor of the reverse edge to keep the face on the left.
	for (auto& around : outgoing) {
		std::stable_sort(around.begin(), around.end(), [&](int x, int y) {
			return edges[x].angle < edges[y].angle;
		});
		for (size_t k = 0; k < around.size(); ++k) {
			const size_t prev = (k == 0) ? around.size() - 1 : k - 1;
			edges[around[k] ^ 1].next = around[prev];
		}
	}
	for (size_t start = 0; start < edges.size(); ++start) {
		if (restMilliSec() <= 0) { return; }
		if (edges[start].visited) { continue; }
		std::vector<int> boundary;
		Coord twiceArea = 0.0;
		int edge = static_cast<int>(start);
		do {
			HalfEdge& side = edges[edge];
			side.visited = true;
			boundary.push_back(side.from);
			const Coord2d& u = lay.p[side.from];
			const Coord2d& v = lay.p[side.to];
			twiceArea += u[0] * v[1] - u[1] * v[0];
			edge = side.next;
		} while (edge != static_cast<int>(start));
		if (twiceArea <= 0.0 || boundary.size() < 3) { continue; }
		// A bridge may occur twice on a face. Keep the walk for containment and use
		// each circle once when forming triples.
		const auto insideFace = [&](const Coord2d& p) {
			bool inside = false;
			for (size_t k = 0, j = boundary.size() - 1; k < boundary.size(); j = k++) {
				const Coord2d& u = lay.p[boundary[j]];
				const Coord2d& v = lay.p[boundary[k]];
				if ((u[1] > p[1]) != (v[1] > p[1])
					&& p[0] < u[0] + (v[0] - u[0]) * (p[1] - u[1]) / (v[1] - u[1])) {
					inside = !inside;
				}
			}
			return inside;
		};
		std::vector<int> circles = boundary;
		std::sort(circles.begin(), circles.end());
		circles.erase(std::unique(circles.begin(), circles.end()), circles.end());
		for (size_t i = 2; i < circles.size(); ++i) {
			const int x = circles[i];
			for (size_t j = 1; j < i; ++j) {
				const int y = circles[j];
				for (size_t k = 0; k < j; ++k) {
					if (restMilliSec() <= 0) { return; }
					const int z = circles[k];
					std::array<Void, 2> solutions;
					const int count = tangentThree(lay.p[x], r[x], lay.p[y], r[y], lay.p[z], r[z], solutions);
					for (int root = 0; root < count; ++root) {
						const Void& v = solutions[root];
						if (insideFace(v.c)) { addVoid(v.c, v.r); }
					}
				}
			}
		}
	}
	// two contacting circles and one wall.
	for (int w = 0; w < 4 && restMilliSec() > 0; ++w) {
		for (size_t k = 0; k < edges.size(); k += 2) {
			const int i = edges[k].from, j = edges[k].to;
			if (!wall[i][w] || !wall[j][w]) { continue; }
			Coord2d cc; Coord rr;
			if (tangentTwoWall(lay.p[i], r[i], lay.p[j], r[j], w, cc, rr)) { addVoid(cc, rr); }
		}
	}
	// one circle and two walls (a corner): corner c touches walls (c & 1) and 2 + (c >> 1).
	for (int c = 0; c < 4 && restMilliSec() > 0; ++c) {
		for (int i = 0; i < n; ++i) {
			if (!wall[i][c & 1] || !wall[i][2 + (c >> 1)]) { continue; }
			Coord2d cc; Coord rr;
			if (tangentCorner(lay.p[i], r[i], c, cc, rr)) { addVoid(cc, rr); }
		}
	}
	// largest first: the paper's lambda = 1 always picks the largest fitting void.
	std::stable_sort(voids.begin(), voids.end(), [](const Void& x, const Void& y) { return x.r > y.r; });
}

// ---- Specht jump machinery: V1/V2, slackness chi, source/destination classes and batches ----

enum SourceClass { SrcAll = 0, SrcBoundary, SrcFixed, SrcInterior, SrcFree, SrcClassCount };
enum DestClass { DstAll = 0, DstBoundary, DstInterior, DstClassCount };

struct JumpSpec {
	int source;
	int destination;
};

struct ContactInfo {
	std::vector<int> pairContacts;
	std::vector<int> wallContacts;
	std::vector<std::vector<int>> adj;
	std::vector<std::vector<unsigned char>> adjacent;
};

ContactInfo buildContactInfo(const common::Layout& lay, const std::vector<Coord>& a, Coord tol,
	const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	ContactInfo ci;
	ci.pairContacts.assign(static_cast<size_t>(n), 0);
	ci.wallContacts.assign(static_cast<size_t>(n), 0);
	ci.adj.resize(static_cast<size_t>(n));
	ci.adjacent.assign(static_cast<size_t>(n), std::vector<unsigned char>(static_cast<size_t>(n), 0));
	for (int i = 0; i < n; ++i) {
		if ((i & 15) == 0 && restMilliSec() <= 0) { return ci; }
		for (int j = 0; j < i; ++j) {
			if (std::hypot(lay.p[i][0] - lay.p[j][0], lay.p[i][1] - lay.p[j][1])
				- (a[i] + a[j]) * lay.s <= tol) {
				ci.adj[i].push_back(j);
				ci.adj[j].push_back(i);
				ci.adjacent[i][j] = ci.adjacent[j][i] = 1;
				++ci.pairContacts[i];
				++ci.pairContacts[j];
			}
		}
		for (int w = 0; w < 4; ++w) {
			if (wallGap(lay.p[i], w) - a[i] * lay.s <= tol) { ++ci.wallContacts[i]; }
		}
	}
	return ci;
}

// The larger circles in V1 are kept whenever the current candidate does not overlap an already
// selected void.  V1 itself is intentionally allowed to contain overlapping alternatives.
std::vector<Void> selectNonOverlappingVoids(const std::vector<Void>& v1,
	const TimeLeft& restMilliSec)
{
	std::vector<Void> v2;
	v2.reserve(v1.size());
	for (size_t k = 0; k < v1.size(); ++k) {
		if (restMilliSec() <= 0) { break; }
		const Void& v = v1[k];
		bool overlapsSelected = false;
		for (size_t q = 0; q < v2.size(); ++q) {
			if (std::hypot(v.c[0] - v2[q].c[0], v.c[1] - v2[q].c[1]) < v.r + v2[q].r - ClearTol) {
				overlapsSelected = true;
				break;
			}
		}
		if (!overlapsSelected) { v2.push_back(v); }
	}
	return v2;
}

// Internal Soddy circle of three mutually externally tangent circles (paper 3 equation 3.2).
inline Coord soddyRadius(Coord r1, Coord r2, Coord r3) {
	if (!(r1 > 0.0) || !(r2 > 0.0) || !(r3 > 0.0)) { return 0.0; }
	const Coord numerator = r1 * r2 * r3;
	const Coord denominator = r1 * r2 + r2 * r3 + r3 * r1
		+ 2.0 * std::sqrt((r1 + r2 + r3) * numerator);
	return (denominator > 0.0) ? (numerator / denominator) : 0.0;
}

// chi_i = (rhoHat_i - r4_i) / r_i (paper 3 equation 3.10).  The translation does not specify the
// exact neighbourhood/triple convention.  Here rhoHat_i is the largest V1 void whose closed disk
// meets circle i, and r4_i is the smallest positive internal Soddy radius among all contact
// triangles containing i.  A non-positive difference is clamped to zero, as chi_i >= 0.
std::vector<Coord> computeSlackness(const common::Layout& lay, const std::vector<Coord>& a,
	Coord sGeo, const std::vector<Void>& v1, const ContactInfo& ci, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	std::vector<Coord> rhoHat(static_cast<size_t>(n), 0.0);
	std::vector<Coord> r4(static_cast<size_t>(n), common::Inf);
	const Coord neighborTol = 1e-6 * common::max2(1.0, sGeo);
	for (size_t k = 0; k < v1.size(); ++k) {
		if ((k & 31) == 0 && restMilliSec() <= 0) { break; }
		const Void& v = v1[k];
		for (int i = 0; i < n; ++i) {
			if (std::hypot(v.c[0] - lay.p[i][0], v.c[1] - lay.p[i][1])
				<= v.r + a[i] * sGeo + neighborTol) {
				rhoHat[i] = common::max2(rhoHat[i], v.r);
			}
		}
	}
	for (int i = 0; i < n; ++i) {
		if (restMilliSec() <= 0) { break; }
		for (size_t jj = 0; jj < ci.adj[i].size(); ++jj) {
			const int j = ci.adj[i][jj];
			if (j <= i) { continue; }
			for (size_t kk = 0; kk < ci.adj[i].size(); ++kk) {
				const int k = ci.adj[i][kk];
				if (k <= j || !ci.adjacent[j][k]) { continue; }
				const Coord r = soddyRadius(a[i] * sGeo, a[j] * sGeo, a[k] * sGeo);
				if (!(r > 0.0)) { continue; }
				r4[i] = common::min2(r4[i], r);
				r4[j] = common::min2(r4[j], r);
				r4[k] = common::min2(r4[k], r);
			}
		}
	}
	std::vector<Coord> chi(static_cast<size_t>(n), 0.0);
	for (int i = 0; i < n; ++i) {
		const Coord reference = (r4[i] < common::Inf) ? r4[i] : 0.0;
		const Coord denominator = a[i] * sGeo;
		chi[i] = (denominator > 0.0)
			? common::max2(0.0, rhoHat[i] - reference) / denominator : 0.0;
	}
	return chi;
}

inline bool voidTouchesBoundary(const Void& v, Coord tol) {
	return common::min2(common::min2(wallGap(v.c, 0), wallGap(v.c, 1)),
		common::min2(wallGap(v.c, 2), wallGap(v.c, 3))) <= v.r + tol;
}

// P1 (paper 3 section b): the contact threshold may exceed the numerical contact tolerance.
// Start at `contactTol` and step upward geometrically until |V1| is near the paper's rough
// reference 2N (relative band `contactVoidBand`), or until the threshold reaches `contactTolMax`.
// The returned tolerance and the matching V1 are kept together so the contact graph, slackness
// and destination voids all derive from the same graph.
struct ContactTolChoice {
	Coord tol;
	std::vector<Void> v1;

	ContactTolChoice() : tol(0.0) {}
};

ContactTolChoice chooseContactTolerance(const common::Layout& lay, const std::vector<Coord>& a,
	Coord sGeo, const common::Params& pr, const TimeLeft& restMilliSec)
{
	ContactTolChoice best;
	best.tol = pr.contactTol;
	const int n = static_cast<int>(a.size());
	if (!pr.useAdaptiveContactTol || n < pr.contactAdaptiveMinCircles || a.empty()
		|| !(lay.s > 0.0) || !std::isfinite(lay.s)) {
		findVoids(lay, a, sGeo, best.tol, best.v1, restMilliSec);
		return best;
	}
	const Coord k = (pr.contactRelativeSplit > 0 && n >= pr.contactRelativeSplit)
		? pr.contactTolRelMaxLarge : pr.contactTolRelMax;
	Coord cap = common::max2(pr.contactTol, pr.contactTolMax);
	if (k > 0.0) {
		const Coord relCap = k * lay.s;
		if (std::isfinite(relCap)) {
			const Coord absCap = common::max2(pr.contactTol, pr.contactTolMax);
			cap = common::max2(pr.contactTol, common::min2(absCap, relCap));
		}
	}
	const Coord target = common::max2(1.0, pr.contactVoidTarget * static_cast<Coord>(n));
	const Coord band = common::max2(0.0, common::min2(1.0, pr.contactVoidBand));
	const Coord low = target * (1.0 - band);
	const Coord high = target * (1.0 + band);
	const Coord factor = (pr.contactTolFactor > 1.0) ? pr.contactTolFactor : 10.0;
	const int maxTries = common::max2(0, pr.contactTolMaxTries);
	Coord tol = pr.contactTol;
	Coord bestDist = common::Inf;
	for (int attempt = 0; attempt <= maxTries && restMilliSec() > 0; ++attempt) {
		std::vector<Void> v1;
		findVoids(lay, a, sGeo, tol, v1, restMilliSec);
		const Coord count = static_cast<Coord>(v1.size());
		const Coord dist = std::fabs(count - target);
		if (dist < bestDist) {
			bestDist = dist;
			best.tol = tol;
			best.v1.swap(v1);
		}
		if (count >= low && count <= high) { return best; }
		if (count > high || tol >= cap) { break; }
		tol = common::min2(cap, tol * factor);
		if (!(tol > best.tol)) { break; }
	}
	return best;
}

struct JumpField {
	std::vector<Void> v1;
	std::vector<Void> v2;
	std::vector<Coord> chi;
	std::vector<std::vector<int>> sources; // indexed by SourceClass.
	std::vector<std::vector<int>> destinations; // indexed by DestClass, values index V2.
};

bool buildJumpField(const common::Layout& base, const std::vector<Coord>& a, Coord sGeo,
	const common::Params& pr, const TimeLeft& restMilliSec, JumpField& field)
{
	const int n = static_cast<int>(a.size());
	field.v1.clear();
	field.v2.clear();
	field.chi.clear();
	field.sources.assign(SrcClassCount, std::vector<int>());
	field.destinations.assign(DstClassCount, std::vector<int>());
	ContactTolChoice choice = chooseContactTolerance(base, a, sGeo, pr, restMilliSec);
	field.v1.swap(choice.v1);
	if (field.v1.empty() || restMilliSec() <= 0) { return false; }
	field.v2 = selectNonOverlappingVoids(field.v1, restMilliSec);
	if (field.v2.empty() || restMilliSec() <= 0) { return false; }
	const ContactInfo ci = buildContactInfo(base, a, choice.tol, restMilliSec);
	if (restMilliSec() <= 0) { return false; }
	field.chi = computeSlackness(base, a, sGeo, field.v1, ci, restMilliSec);
	if (restMilliSec() <= 0) { return false; }
	for (int i = 0; i < n; ++i) {
		field.sources[SrcAll].push_back(i);
		const bool boundary = ci.wallContacts[i] > 0;
		if (boundary) { field.sources[SrcBoundary].push_back(i); }
		else { field.sources[SrcInterior].push_back(i); }
		// In two dimensions a circle with at least three contacts is treated as locally fixed;
		// fewer than three contacts leave it under-constrained (free / rattler-like).
		if (ci.wallContacts[i] + ci.pairContacts[i] >= 3) {
			field.sources[SrcFixed].push_back(i);
		} else {
			field.sources[SrcFree].push_back(i);
		}
	}
	for (size_t k = 0; k < field.v2.size(); ++k) {
		if ((k & 31) == 0 && restMilliSec() <= 0) { return false; }
		const int id = static_cast<int>(k);
		field.destinations[DstAll].push_back(id);
		if (voidTouchesBoundary(field.v2[k], pr.voidBoundaryTol)) {
			field.destinations[DstBoundary].push_back(id);
		} else {
			field.destinations[DstInterior].push_back(id);
		}
	}
	return restMilliSec() > 0;
}

struct BatchMoveResult {
	common::Positions p;
	int moved;
	Coord cap;

	BatchMoveResult() : moved(0), cap(0.0) {}
};

// Match a whole source list against the one-use destinations of V2.  With lambda=1 the largest
// fitting void is selected.  `slackOrder` is the explicit chi extension: loose circles choose
// first, whereas the paper's radius order always processes larger circles first.
BatchMoveResult applyBatchJump(const common::Layout& base, const std::vector<Coord>& a,
	const JumpField& field, int sourceClass, int destClass, Coord sMove, Coord lambda,
	bool slackOrder, const TimeLeft& restMilliSec)
{
	BatchMoveResult result;
	result.p = base.p;
	const std::vector<int>& selectedSources = field.sources[sourceClass];
	const std::vector<int>& selectedDestinations = field.destinations[destClass];
	if (selectedSources.empty() || selectedDestinations.empty()) { return result; }
	std::vector<int> order = selectedSources;
	std::stable_sort(order.begin(), order.end(), [&](int i, int j) {
		if (slackOrder && field.chi[i] != field.chi[j]) { return field.chi[i] > field.chi[j]; }
		if (a[i] != a[j]) { return a[i] > a[j]; }
		if (field.chi[i] != field.chi[j]) { return field.chi[i] > field.chi[j]; }
		return i < j;
	});
	if (lambda < 0.0) { lambda = 0.0; }
	if (lambda > 1.0) { lambda = 1.0; }
	const Coord fitTol = 1e-9 * common::max2(1.0, sMove);
	std::vector<unsigned char> used(field.v2.size(), 0);
	int moved = 0;
	for (size_t si = 0; si < order.size(); ++si) {
		if (restMilliSec() <= 0) { break; }
		const int i = order[si];
		const Coord need = a[i] * sMove;
		std::vector<int> fits;
		for (size_t dk = 0; dk < selectedDestinations.size(); ++dk) {
			if ((dk & 31) == 0 && restMilliSec() <= 0) { break; }
			const int d = selectedDestinations[dk];
			if (used[d] || field.v2[d].r + fitTol < need) { continue; }
			fits.push_back(d);
		}
		if (restMilliSec() <= 0) { break; }
		if (fits.empty()) { continue; }
		// The destination lists inherit V2's decreasing-radius order.  lambda=1 -> index 0,
		// lambda=0 -> the last (smallest still fitting) destination.
		const int index = static_cast<int>(std::llround(
			(1.0 - lambda) * static_cast<Coord>(fits.size() - 1)));
		const int d = fits[index < 0 ? 0 : ((index >= static_cast<int>(fits.size()))
			? static_cast<int>(fits.size()) - 1 : index)];
		result.p[i] = field.v2[d].c;
		used[d] = 1;
		++moved;
	}
	result.moved = moved;
	if (moved > 0) { result.cap = geom::capScale(result.p, a); }
	return result;
}

bool validBatchMove(const BatchMoveResult& r, Coord sMove) {
	// A batch is constructed to be feasible at sMove.  Allow for the analytic tangency residual;
	// the returned layout is still always priced by the exact capScale below.
	return r.moved > 0 && r.cap > 0.0 && r.cap + 1e-6 * sMove >= sMove;
}

bool tryJumpSpec(const JumpField& field, const common::Layout& base, const std::vector<Coord>& a,
	const JumpSpec& spec, Coord sMove, const common::Params& pr, common::Rng& rng,
	const TimeLeft& restMilliSec, BatchMoveResult& result)
{
	if (restMilliSec() <= 0) { return false; }
	const bool slackOrder = (pr.voidSlackOrderProb > 0.0
		&& rng.random01() < pr.voidSlackOrderProb);
	result = applyBatchJump(base, a, field, spec.source, spec.destination, sMove,
		pr.voidLambda, slackOrder, restMilliSec);
	return validBatchMove(result, sMove);
}

// Jump one or two batches into V2.  With probability `voidSlackOrderProb`, chi chooses the source
// priority; otherwise the source list is radius-sorted as in the paper.  A double protocol
// (IA-FA, IA-FI, AA-FA, IB-BA) rebuilds contacts and voids between its two jumps.
bool jumpIntoVoid(common::Layout& out, const common::Layout& current, const std::vector<Coord>& a,
	const common::Params& pr, common::Rng& rng, const TimeLeft& restMilliSec)
{
	if (restMilliSec() <= 0) { return false; }
	const int n = static_cast<int>(a.size());
	if (n < 2) { return false; }
	const JumpSpec allSpecs[] = {
		{SrcAll, DstAll}, {SrcAll, DstBoundary}, {SrcAll, DstInterior},
		{SrcBoundary, DstAll}, {SrcBoundary, DstBoundary}, {SrcBoundary, DstInterior},
		{SrcFixed, DstAll}, {SrcFixed, DstBoundary}, {SrcFixed, DstInterior},
		{SrcInterior, DstAll}, {SrcInterior, DstBoundary}, {SrcInterior, DstInterior},
		{SrcFree, DstAll}, {SrcFree, DstBoundary}, {SrcFree, DstInterior}
	};
	struct Protocol { JumpSpec first; JumpSpec second; };
	const Protocol protocols[] = {
		{{SrcInterior, DstAll}, {SrcFixed, DstAll}},       // IA-FA
		{{SrcInterior, DstAll}, {SrcFixed, DstInterior}},  // IA-FI
		{{SrcAll, DstAll}, {SrcFixed, DstAll}},            // AA-FA
		{{SrcInterior, DstBoundary}, {SrcBoundary, DstAll}} // IB-BA
	};
	const int allCount = static_cast<int>(sizeof(allSpecs) / sizeof(allSpecs[0]));
	const int protocolCount = static_cast<int>(sizeof(protocols) / sizeof(protocols[0]));
	// A dense packing leaves voids smaller than its smallest circle.  Search at the current scale
	// first; if nothing fits, allow the packing to be loosened by `voidShrinkTol` (the moved layout
	// then restarts from that smaller scale and the compaction has to win the room back).
	const Coord scales[2] = { out.s, out.s * (1.0 - pr.voidShrinkTol) };
	for (int attempt = 0; attempt < 2 && restMilliSec() > 0; ++attempt) {
		const Coord sMove = scales[attempt];
		JumpField field;
		if (!buildJumpField(current, a, sMove, pr, restMilliSec, field)) { continue; }
		const bool doubleJump = pr.useDoubleVoidJump
			&& rng.random01() < pr.voidDoubleJumpProb;
		int firstSource = -1, firstDest = -1;
		int secondSource = -1, secondDest = -1;
		if (doubleJump) {
			const Protocol& protocol = protocols[rng.randomInt(protocolCount)];
			firstSource = protocol.first.source;
			firstDest = protocol.first.destination;
			secondSource = protocol.second.source;
			secondDest = protocol.second.destination;
		} else {
			const JumpSpec& spec = allSpecs[rng.randomInt(allCount)];
			firstSource = spec.source;
			firstDest = spec.destination;
		}
		BatchMoveResult first;
		bool foundFirst = false;
		foundFirst = tryJumpSpec(field, current, a, JumpSpec{firstSource, firstDest},
			sMove, pr, rng, restMilliSec, first);
		if (!foundFirst) {
			// The randomly drawn class may be empty.  Try the other paper combinations without
			// rebuilding the same V1/V2 field.
			const int offset = rng.randomInt(allCount);
			for (int k = 0; k < allCount && restMilliSec() > 0; ++k) {
				const JumpSpec& spec = allSpecs[(offset + k) % allCount];
				if (tryJumpSpec(field, current, a, spec, sMove, pr, rng, restMilliSec, first)) {
					foundFirst = true;
					break;
				}
			}
		}
		if (!foundFirst) { continue; }

		BatchMoveResult finalMove = first;
		if (doubleJump && secondSource >= 0 && secondDest >= 0 && restMilliSec() > 0) {
			// Rebuild contacts and voids at the configuration produced by the first jump.
			common::Layout afterFirst(first.p, sMove);
			JumpField secondField;
			if (buildJumpField(afterFirst, a, sMove, pr, restMilliSec, secondField)) {
				BatchMoveResult second;
				if (tryJumpSpec(secondField, afterFirst, a, JumpSpec{secondSource, secondDest},
					sMove, pr, rng, restMilliSec, second)) {
					finalMove = second;
				}
			}
		}
		out.p = finalMove.p;
		out.s = common::min2(out.s, (1.0 - pr.eta) * finalMove.cap);
		return true;
	}
	return false;
}

// exchange the centres of two circles with similar radii that are currently in contact: the two
// pockets keep their geometry, only the radii sitting in them change.
bool swapCircles(common::Layout& out, const common::Layout& current, const std::vector<Coord>& a,
	const common::Params& pr, common::Rng& rng, const TimeLeft& restMilliSec)
{
	if (restMilliSec() <= 0) { return false; }
	const int n = static_cast<int>(a.size());
	const Coord contactTol = chooseContactTolerance(current, a, current.s, pr, restMilliSec).tol;
	struct Pair { int i, j; };
	std::vector<Pair> candidates;
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < i; ++j) {
			if (std::fabs(a[i] - a[j]) > pr.swapRadiusTol) { continue; }
			if (std::hypot(current.p[i][0] - current.p[j][0], current.p[i][1] - current.p[j][1])
				- (a[i] + a[j]) * current.s > contactTol) { continue; }
			Pair q; q.i = i; q.j = j;
			candidates.push_back(q);
		}
	}
	if (candidates.empty()) { return false; }
	const int tries = (candidates.size() > 8) ? 8 : static_cast<int>(candidates.size());
	for (int t = 0; t < tries; ++t) {
		const Pair& q = candidates[rng.randomInt(static_cast<int>(candidates.size()))];
		common::Positions p = current.p;
		p[q.i] = current.p[q.j];
		p[q.j] = current.p[q.i];
		const Coord cap = geom::capScale(p, a);
		if (!(cap >= (1.0 - pr.moveLossTol) * current.s)) { continue; }
		out.p = p;
		out.s = common::min2(current.s, (1.0 - pr.eta) * cap);
		return true;
	}
	return false;
}

// rotate the centres along a chain of contacting circles.
bool cyclicShift(common::Layout& out, const common::Layout& current, const std::vector<Coord>& a,
	const common::Params& pr, common::Rng& rng, const TimeLeft& restMilliSec)
{
	if (restMilliSec() <= 0) { return false; }
	const int n = static_cast<int>(a.size());
	if (n < 4) { return false; }
	const Coord contactTol = chooseContactTolerance(current, a, current.s, pr, restMilliSec).tol;
	std::vector<std::vector<int>> adj(static_cast<size_t>(n));
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < i; ++j) {
			if (std::hypot(current.p[i][0] - current.p[j][0], current.p[i][1] - current.p[j][1])
				- (a[i] + a[j]) * current.s <= contactTol) {
				adj[i].push_back(j);
				adj[j].push_back(i);
			}
		}
	}
	for (int attempt = 0; attempt < 8 && restMilliSec() > 0; ++attempt) {
		std::vector<int> chain;
		std::vector<char> used(static_cast<size_t>(n), 0);
		const int start = rng.randomInt(n);
		chain.push_back(start);
		used[start] = 1;
		const int span = (pr.chainLimit > 2) ? (pr.chainLimit - 2) : 1;
		const int target = 3 + rng.randomInt(span);
		while (static_cast<int>(chain.size()) < target) {
			const std::vector<int>& nb = adj[chain.back()];
			std::vector<int> free;
			for (size_t k = 0; k < nb.size(); ++k) { if (!used[nb[k]]) { free.push_back(nb[k]); } }
			if (free.empty()) { break; }
			const int pick = free[rng.randomInt(static_cast<int>(free.size()))];
			used[pick] = 1;
			chain.push_back(pick);
		}
		if (chain.size() < 3) { continue; }
		common::Positions p = current.p;
		for (size_t k = 0; k + 1 < chain.size(); ++k) { p[chain[k]] = current.p[chain[k + 1]]; }
		p[chain.back()] = current.p[chain[0]];
		const Coord cap = geom::capScale(p, a);
		if (!(cap >= (1.0 - pr.moveLossTol) * current.s)) { continue; }
		out.p = p;
		out.s = common::min2(current.s, (1.0 - pr.eta) * cap);
		return true;
	}
	return false;
}

} // namespace moves


// ------------------------------ fit : active contact system tightening -----------------------
namespace fit {

struct Term {
	int type;     // 0 = circle pair, 1 = circle wall.
	int i;
	int j;        // pair: the other circle; wall: 0 left, 1 right, 2 bottom, 3 top.
	Coord target; // a[i] + a[j] for a pair, a[i] for a wall.
};

inline Coord wallGapPos(const common::Positions& p, int i, int w) {
	switch (w) {
	case 0: return p[i][0];
	case 1: return 1.0 - p[i][0];
	case 2: return p[i][1];
	default: return 1.0 - p[i][1];
	}
}

// signed distance to wall `w` for the packed vector `x = [p0x, p0y, ..., s]`.
inline Coord wallGapAt(const std::vector<Coord>& x, int i, int w, Coord& gx, Coord& gy) {
	switch (w) {
	case 0: gx = 1.0; gy = 0.0; return x[2 * i];
	case 1: gx = -1.0; gy = 0.0; return 1.0 - x[2 * i];
	case 2: gx = 0.0; gy = 1.0; return x[2 * i + 1];
	default: gx = 0.0; gy = -1.0; return 1.0 - x[2 * i + 1];
	}
}

// Gaussian elimination with partial pivoting, solving `H * b = b` in place.
bool solveLinear(std::vector<Coord>& H, int dim, std::vector<Coord>& b) {
	for (int col = 0; col < dim; ++col) {
		int pivot = col;
		for (int r = col + 1; r < dim; ++r) {
			if (std::fabs(H[r * dim + col]) > std::fabs(H[pivot * dim + col])) { pivot = r; }
		}
		if (!(std::fabs(H[pivot * dim + col]) > 0.0)) { return false; }
		if (pivot != col) {
			for (int k = col; k < dim; ++k) { std::swap(H[col * dim + k], H[pivot * dim + k]); }
			std::swap(b[col], b[pivot]);
		}
		const Coord d = H[col * dim + col];
		for (int r = col + 1; r < dim; ++r) {
			const Coord f = H[r * dim + col] / d;
			if (f == 0.0) { continue; }
			for (int k = col; k < dim; ++k) { H[r * dim + k] -= f * H[col * dim + k]; }
			b[r] -= f * b[col];
		}
	}
	for (int r = dim - 1; r >= 0; --r) {
		Coord sum = b[r];
		for (int k = r + 1; k < dim; ++k) { sum -= H[r * dim + k] * b[k]; }
		b[r] = sum / H[r * dim + r];
	}
	return true;
}

// Least squares `min ||A d - b||_2` by Householder QR; `A` is row-major (rows x cols), rows >= cols.
// `A` and `b` are overwritten and `d` receives the solution.  Used to solve the stacked LM system
// `[J; sqrt(mu) I] d = [-r; 0]` directly, instead of the normal equations `J^T J + mu I`, whose
// condition number is the square of the one that actually matters.
bool solveLeastSquares(std::vector<Coord>& A, int rows, int cols, std::vector<Coord>& b, std::vector<Coord>& d)
{
	std::vector<Coord> h(static_cast<size_t>(rows));
	for (int col = 0; col < cols; ++col) {
		Coord normX = 0.0;
		for (int r = col; r < rows; ++r) {
			const Coord v = A[static_cast<size_t>(r) * cols + col];
			normX += v * v;
		}
		normX = std::sqrt(normX);
		if (!(normX > 0.0)) { return false; } // a zero column means a rank-deficient model.
		const Coord alpha = (A[static_cast<size_t>(col) * cols + col] > 0.0) ? -normX : normX;
		Coord hNorm2 = 0.0;
		for (int r = col; r < rows; ++r) {
			h[r] = A[static_cast<size_t>(r) * cols + col];
			if (r == col) { h[r] -= alpha; }
			hNorm2 += h[r] * h[r];
		}
		if (!(hNorm2 > 0.0)) { return false; }
		const Coord beta = 2.0 / hNorm2;
		for (int c = col; c < cols; ++c) {
			Coord dot = 0.0;
			for (int r = col; r < rows; ++r) { dot += h[r] * A[static_cast<size_t>(r) * cols + c]; }
			dot *= beta;
			for (int r = col; r < rows; ++r) { A[static_cast<size_t>(r) * cols + c] -= dot * h[r]; }
		}
		Coord dotB = 0.0;
		for (int r = col; r < rows; ++r) { dotB += h[r] * b[r]; }
		dotB *= beta;
		for (int r = col; r < rows; ++r) { b[r] -= dotB * h[r]; }
	}
	d.assign(static_cast<size_t>(cols), 0.0);
	for (int r = cols - 1; r >= 0; --r) {
		Coord sum = b[r];
		for (int c = r + 1; c < cols; ++c) { sum -= A[static_cast<size_t>(r) * cols + c] * d[c]; }
		const Coord diag = A[static_cast<size_t>(r) * cols + r];
		if (!(std::fabs(diag) > 0.0)) { return false; }
		d[r] = sum / diag;
	}
	return true;
}

// Build the near-critical contact system and minimize its residuals over (centers, scale)
// with damped Gauss-Newton. `tol` is the absolute gap that makes a constraint active.
Coord refine(common::Layout& layout, const std::vector<Coord>& a, Coord tol,
	const TimeLeft& restMilliSec, int maxIter)
{
	const int n = static_cast<int>(a.size());
	Coord bestS = geom::capScale(layout.p, a);
	if (!(bestS > 0.0) || n <= 1) { return bestS; }

	std::vector<Term> terms;
	for (int i = 0; i < n; ++i) {
		int w = 0;
		Coord nearest = wallGapPos(layout.p, i, 0);
		for (int k = 1; k < 4; ++k) {
			const Coord d = wallGapPos(layout.p, i, k);
			if (d < nearest) { nearest = d; w = k; }
		}
		if (nearest - bestS * a[i] <= tol) {
			Term t; t.type = 1; t.i = i; t.j = w; t.target = a[i];
			terms.push_back(t);
		}
		for (int j = 0; j < i; ++j) {
			const Coord dx = layout.p[i][0] - layout.p[j][0];
			const Coord dy = layout.p[i][1] - layout.p[j][1];
			const Coord d = std::sqrt(dx * dx + dy * dy);
			if (d - bestS * (a[i] + a[j]) <= tol) {
				Term t; t.type = 0; t.i = i; t.j = j; t.target = a[i] + a[j];
				terms.push_back(t);
			}
		}
	}
	const int m = static_cast<int>(terms.size());
	if (m == 0) { return bestS; }

	const int dim = 2 * n + 1;
	std::vector<Coord> x(dim), trial(dim);
	for (int i = 0; i < n; ++i) { x[2 * i] = layout.p[i][0]; x[2 * i + 1] = layout.p[i][1]; }
	x[2 * n] = bestS;

	std::vector<Coord> residual(m), jac(static_cast<size_t>(m) * dim);
	std::vector<Coord> H(static_cast<size_t>(dim) * dim), g(dim), step(dim);
	Coord lambda = 1e-8;
	Coord bestCap = bestS;
	common::Positions bestP = layout.p;

	for (int iter = 0; iter < maxIter && restMilliSec() > 0; ++iter) {
		Coord norm2 = 0.0;
		for (int k = 0; k < m; ++k) {
			const Term& t = terms[k];
			const size_t base = static_cast<size_t>(k) * dim;
			for (int q = 0; q < dim; ++q) { jac[base + q] = 0.0; }
			if (t.type == 0) {
				const Coord dx = x[2 * t.i] - x[2 * t.j];
				const Coord dy = x[2 * t.i + 1] - x[2 * t.j + 1];
				const Coord d = std::sqrt(dx * dx + dy * dy);
				residual[k] = d - x[2 * n] * t.target;
				if (d > 0.0) {
					const Coord nx = dx / d, ny = dy / d;
					jac[base + 2 * t.i] = nx;
					jac[base + 2 * t.i + 1] = ny;
					jac[base + 2 * t.j] = -nx;
					jac[base + 2 * t.j + 1] = -ny;
				}
				jac[base + 2 * n] = -t.target;
			} else {
				Coord gx, gy;
				const Coord h = wallGapAt(x, t.i, t.j, gx, gy);
				residual[k] = h - x[2 * n] * t.target;
				jac[base + 2 * t.i] = gx;
				jac[base + 2 * t.i + 1] = gy;
				jac[base + 2 * n] = -t.target;
			}
			norm2 += residual[k] * residual[k];
		}
		if (norm2 <= 1e-30) { break; }

		for (int r = 0; r < dim; ++r) {
			for (int c = 0; c < dim; ++c) { H[static_cast<size_t>(r) * dim + c] = 0.0; }
			g[r] = 0.0;
		}
		for (int k = 0; k < m; ++k) {
			const size_t base = static_cast<size_t>(k) * dim;
			for (int r = 0; r < dim; ++r) {
				const Coord jr = jac[base + r];
				if (jr == 0.0) { continue; }
				g[r] += jr * residual[k];
				for (int c = 0; c < dim; ++c) { H[static_cast<size_t>(r) * dim + c] += jr * jac[base + c]; }
			}
		}
		for (int r = 0; r < dim; ++r) {
			H[static_cast<size_t>(r) * dim + r] += lambda;
			step[r] = -g[r];
		}
		if (!solveLinear(H, dim, step)) { break; }

		for (int r = 0; r < dim; ++r) { trial[r] = x[r] + step[r]; }
		if (!(trial[2 * n] > 0.0)) { lambda *= 10.0; continue; }

		Coord trialNorm2 = 0.0;
		for (int k = 0; k < m; ++k) {
			const Term& t = terms[k];
			Coord r;
			if (t.type == 0) {
				const Coord dx = trial[2 * t.i] - trial[2 * t.j];
				const Coord dy = trial[2 * t.i + 1] - trial[2 * t.j + 1];
				r = std::sqrt(dx * dx + dy * dy) - trial[2 * n] * t.target;
			} else {
				Coord gx, gy;
				r = wallGapAt(trial, t.i, t.j, gx, gy) - trial[2 * n] * t.target;
			}
			trialNorm2 += r * r;
		}

		if (trialNorm2 < norm2) {
			x = trial;
			lambda = common::max2(lambda * 0.3, 1e-14);
			common::Positions q(n);
			for (int i = 0; i < n; ++i) { q[i][0] = x[2 * i]; q[i][1] = x[2 * i + 1]; }
			const Coord cap = geom::capScale(q, a);
			if (cap > bestCap) { bestCap = cap; bestP = q; }
		} else {
			lambda *= 10.0;
			if (lambda > 1e6) { break; }
		}
	}

	if (bestCap > bestS) { layout.p = bestP; }
	return bestCap;
}

// ------------------------------ exact polish : SUMT + contact equations ----------------------
//
// `refine` above only drives the residuals of a *fixed* contact set to zero: it makes a layout
// exactly tangent at its current scale and cannot push the common scale up.  The judge compares
// the reported side length against the known optima with an absolute tolerance of 1e-10, and a
// residual-only solve leaves the centers a few 1e-6 away from the rigid solution, which already
// shows up as 1e-11 relative in `L` because `L(p)` is stationary at a jammed configuration.
//
// The polish below follows the SUMT / contact-equation route of the reference papers (see
// docs/alg1-exact-polish.md for the derivation and the parameter choice):
//
//   1. SUMT: minimise `1 / (lambda * s^2) + E`, where `E` is the squared overlap of every circle
//      pair and of every circle against all four walls.  The first term shrinks the container,
//      the penalty rejects overlap, and a growing `lambda` drives the residual overlap down to
//      ~1e-15 while `s` reaches the jammed scale of the current basin.
//   2. Contact equations at the frozen scale: damped Newton on the signed gaps.
//   3. `geom::capScale` converts the polished centers into the exact feasible scale.
//
// Stage 1 is the only stage that can *increase* the packing scale, stage 2 supplies the
// machine-precision tangency and stage 3 removes the last safety margin before reporting.

// residuals and jacobian of `E + 1 / (lambda * s^2)` at the packed vector `x = [p0x, p0y, ..., s]`.
struct Penalty {
	std::vector<Coord> r; // one entry per overlapping constraint plus the container pull.
	std::vector<Coord> j; // row-major jacobian, `r.size() * dim` entries.
	int dim;

	Penalty() : dim(0) {}

	void reset(int dim_) { dim = dim_; r.clear(); j.clear(); }

	size_t addRow(Coord value) {
		const size_t idx = r.size();
		r.push_back(value);
		j.resize(j.size() + static_cast<size_t>(dim), 0.0);
		return idx;
	}
};

// build `E + 1 / (lambda * s^2)` from its residuals.  Walls are handled through `wallGapAt`, so
// a circle pressed into a corner generates both of its wall overlaps.
void buildPenalty(const std::vector<Coord>& x, const std::vector<Coord>& a, Coord lambda, Penalty& sys) {
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n + 1;
	const Coord s = x[2 * n];
	Coord gx = 0.0;
	Coord gy = 0.0;
	sys.reset(dim);
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < i; ++j) {
			const Coord dx = x[2 * i] - x[2 * j];
			const Coord dy = x[2 * i + 1] - x[2 * j + 1];
			const Coord dist = std::sqrt(dx * dx + dy * dy);
			const Coord target = a[i] + a[j];
			const Coord overlap = target * s - dist;
			if (!(overlap > 0.0)) { continue; }
			const size_t row = sys.addRow(overlap);
			Coord* jr = &sys.j[row * static_cast<size_t>(dim)];
			if (dist > 0.0) {
				jr[2 * i] = -dx / dist;
				jr[2 * i + 1] = -dy / dist;
				jr[2 * j] = dx / dist;
				jr[2 * j + 1] = dy / dist;
			}
			jr[2 * n] = target;
		}
		for (int w = 0; w < 4; ++w) {
			const Coord h = wallGapAt(x, i, w, gx, gy);
			const Coord overlap = a[i] * s - h;
			if (!(overlap > 0.0)) { continue; }
			const size_t row = sys.addRow(overlap);
			Coord* jr = &sys.j[row * static_cast<size_t>(dim)];
			jr[2 * i] = -gx;
			jr[2 * i + 1] = -gy;
			jr[2 * n] = a[i];
		}
	}
	const Coord pull = 1.0 / std::sqrt(lambda);
	const size_t row = sys.addRow(pull / s);
	sys.j[row * static_cast<size_t>(dim) + 2 * n] = -pull / (s * s);
}

Coord penaltyNorm2(const Penalty& sys) {
	Coord sum = 0.0;
	for (size_t k = 0; k < sys.r.size(); ++k) { sum += sys.r[k] * sys.r[k]; }
	return sum;
}

// damped Gauss-Newton (Levenberg-Marquardt) on `E + 1 / (lambda * s^2)`.
//
// The step solves the stacked system `[J; sqrt(mu) I] d = [-r; 0]` by Householder QR, which is the
// same LM model as `J^T J + mu I` but avoids squaring the condition number.  The loop stops when the
// gradient `||J^T r||_inf` drops below `gradTol` (the tolerance the reference papers use for this
// subproblem) instead of after a fixed number of iterations.  That distinction matters: measured on
// 2026-12-14, the polished value of n6s/n6i keeps drifting with the iteration count (12 vs 24), which
// means the subproblem was never actually solved.  `mu` is carried across the SUMT rounds so that the
// ramp does not spend its budget re-discovering a usable step length after every penalty increase.
Coord minimizeAugmented(std::vector<Coord>& x, const std::vector<Coord>& a, Coord lambda,
	const TimeLeft& restMilliSec, int maxIter, Coord gradTol, Coord& mu)
{
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n + 1;
	Penalty sys;
	Penalty trialSys;
	std::vector<Coord> A;
	std::vector<Coord> rhs;
	std::vector<Coord> g(dim), step, trial(dim);
	buildPenalty(x, a, lambda, sys);
	Coord norm2 = penaltyNorm2(sys);
	for (int iter = 0; iter < maxIter; ++iter) {
		if (norm2 <= 1e-32 || restMilliSec() <= 0) { break; }
		const int m = static_cast<int>(sys.r.size());
		for (int q = 0; q < dim; ++q) { g[q] = 0.0; }
		for (int k = 0; k < m; ++k) {
			const Coord* jr = &sys.j[static_cast<size_t>(k) * dim];
			const Coord rk = sys.r[k];
			for (int q = 0; q < dim; ++q) { g[q] += jr[q] * rk; }
		}
		Coord gradMax = 0.0;
		for (int q = 0; q < dim; ++q) { gradMax = common::max2(gradMax, std::fabs(g[q])); }
		if (gradMax <= gradTol) { break; }
		// stack `J` and `sqrt(mu) * I`, then solve the resulting least squares problem by QR.
		const int rows = m + dim;
		const Coord sqrtMu = std::sqrt(mu);
		A.assign(static_cast<size_t>(rows) * dim, 0.0);
		rhs.assign(static_cast<size_t>(rows), 0.0);
		for (int k = 0; k < m; ++k) {
			const Coord* jr = &sys.j[static_cast<size_t>(k) * dim];
			for (int q = 0; q < dim; ++q) { A[static_cast<size_t>(k) * dim + q] = jr[q]; }
			rhs[k] = -sys.r[k];
		}
		for (int q = 0; q < dim; ++q) { A[static_cast<size_t>(m + q) * dim + q] = sqrtMu; }
		if (!solveLeastSquares(A, rows, dim, rhs, step)) {
			mu *= 10.0;
			if (mu > 1e8) { break; }
			continue;
		}
		// The pull residual `1 / (sqrt(lambda) * s)` is strongly nonlinear in `s`: an unrestricted
		// Gauss-Newton step can try to double the scale, create a huge overlap and be rejected on
		// every iteration (the observed stall mode on n5i / n6s).  Limit the scale change only while
		// the packing is still far from feasible; near the solution a full step is what converges.
		const Coord pullResidual = sys.r.back(); // the last residual row is always the container pull.
		const bool farFromFeasible = (norm2 - pullResidual * pullResidual) > 1e-10;
		const Coord scaleLimit = (farFromFeasible ? 0.05 : 0.5) * x[2 * n];
		if (std::fabs(step[2 * n]) > scaleLimit) {
			const Coord shrink = scaleLimit / std::fabs(step[2 * n]);
			for (int q = 0; q < dim; ++q) { step[q] *= shrink; }
		}
		// Backtracking on the residual norm: near the solution the quadratic model of the LM step can
		// overshoot, and rejecting such a step outright would only inflate `mu`.
		Coord alpha = 1.0;
		bool accepted = false;
		for (int ls = 0; ls < 12; ++ls) {
			for (int q = 0; q < dim; ++q) { trial[q] = x[q] + alpha * step[q]; }
			if (!(trial[2 * n] > 1e-8)) { alpha *= 0.5; continue; } // keep the common scale positive.
			buildPenalty(trial, a, lambda, trialSys);
			const Coord trialNorm2 = penaltyNorm2(trialSys);
			if (trialNorm2 < norm2) {
				x = trial;
				sys.r.swap(trialSys.r);
				sys.j.swap(trialSys.j);
				norm2 = trialNorm2;
				mu = common::max2(mu * 0.3, 1e-16);
				accepted = true;
				break;
			}
			alpha *= 0.5;
		}
		if (!accepted) {
			mu *= 10.0;
			if (mu > 1e8) { break; }
		}
	}
	return std::sqrt(norm2);
}

// P1: value and gradient of `0.5 * (1 / (lambda * s^2) + E(x))`, i.e. half the SUMT objective.
// The gradient is `J^T r` of the penalty residual rows, matching the LM stopping norm.  When
// `neighbors` is non-null, pair terms only visit `neighbors[i]` (entries j < i); all four wall
// terms and the container pull are always kept.  Overlap pairs are sparse near a feasible layout,
// so this turns each L-BFGS evaluation from O(n^2) into roughly O(n) pair tests.
Coord augmentedHalfValueAndGradient(const std::vector<Coord>& x, const std::vector<Coord>& a,
	Coord lambda, std::vector<Coord>& grad,
	const std::vector<std::vector<int>>* neighbors = nullptr)
{
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n + 1;
	grad.assign(static_cast<size_t>(dim), 0.0);
	const Coord s = x[2 * n];
	if (!(s > 0.0) || !std::isfinite(s)) { return common::Inf; }
	Coord value = 0.5 / (lambda * s * s);
	grad[2 * n] = -1.0 / (lambda * s * s * s);
	auto addPair = [&](int i, int j) {
		const Coord dx = x[2 * i] - x[2 * j];
		const Coord dy = x[2 * i + 1] - x[2 * j + 1];
		const Coord dist = std::hypot(dx, dy);
		const Coord target = a[i] + a[j];
		const Coord overlap = target * s - dist;
		if (!(overlap > 0.0)) { return; }
		value += 0.5 * overlap * overlap;
		const Coord ux = (dist > 0.0) ? (dx / dist) : 1.0;
		const Coord uy = (dist > 0.0) ? (dy / dist) : 0.0;
		grad[2 * i] -= overlap * ux;
		grad[2 * i + 1] -= overlap * uy;
		grad[2 * j] += overlap * ux;
		grad[2 * j + 1] += overlap * uy;
		grad[2 * n] += overlap * target;
	};
	Coord gx = 0.0;
	Coord gy = 0.0;
	for (int i = 0; i < n; ++i) {
		for (int w = 0; w < 4; ++w) {
			const Coord h = wallGapAt(x, i, w, gx, gy);
			const Coord overlap = a[i] * s - h;
			if (!(overlap > 0.0)) { continue; }
			value += 0.5 * overlap * overlap;
			grad[2 * i] -= overlap * gx;
			grad[2 * i + 1] -= overlap * gy;
			grad[2 * n] += overlap * a[i];
		}
		if (neighbors != nullptr) {
			const std::vector<int>& nb = (*neighbors)[i];
			for (size_t k = 0; k < nb.size(); ++k) { addPair(i, nb[k]); }
		} else {
			for (int j = 0; j < i; ++j) { addPair(i, j); }
		}
	}
	return value;
}

// P1: persistent L-BFGS memory shared by the coarse/fine calls within one SUMT solve.  The caller
// keeps it across the lambda rounds (warm start) and clears it when the neighbour model changes.
struct SumtLbfgsHistory {
	std::vector<std::vector<Coord>> sHist;
	std::vector<std::vector<Coord>> yHist;
	std::vector<Coord> rhoHist;

	void clear() {
		sHist.clear();
		yHist.clear();
		rhoHist.clear();
	}
};

// P1/P2: L-BFGS on the SUMT augmented objective over `(p_0, ..., p_{n-1}, s)`.  P2 switches the
// line search to Hager-Zhang (`useHagerZhangLineSearch`; Armijo remains as the A/B fallback) and
// maintains the neighbour list through `adjState`.  The history uses a relative curvature guard
// so that it remains usable down to the 1e-13 gradient tolerance.
Coord minimizeAugmentedLbfgs(std::vector<Coord>& x, const std::vector<Coord>& a, Coord lambda,
	const TimeLeft& restMilliSec, int maxIter, Coord gradTol, SumtLbfgsHistory& history,
	const common::Params& pr, common::NeighborState* adjState = nullptr)
{
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n + 1;
	auto dot = [&](const std::vector<Coord>& u, const std::vector<Coord>& v) {
		Coord z = 0.0;
		for (int k = 0; k < dim; ++k) { z += u[k] * v[k]; }
		return z;
	};
	auto maxAbs = [&](const std::vector<Coord>& v) {
		Coord z = 0.0;
		for (int k = 0; k < dim; ++k) { z = common::max2(z, std::fabs(v[k])); }
		return z;
	};
	std::vector<Coord> g(static_cast<size_t>(dim)), gNew(static_cast<size_t>(dim));
	std::vector<Coord> xNew(static_cast<size_t>(dim)), d(static_cast<size_t>(dim));
	std::vector<Coord> q(static_cast<size_t>(dim)), tmp(static_cast<size_t>(dim));
	if (!history.sHist.empty() && static_cast<int>(history.sHist.back().size()) != dim) {
		history.clear();
	}
	std::vector<std::vector<Coord>>& sHist = history.sHist;
	std::vector<std::vector<Coord>>& yHist = history.yHist;
	std::vector<Coord>& rhoHist = history.rhoHist;
	const int memory = 8;

	auto eval = [&](const std::vector<Coord>& v, std::vector<Coord>& grad) -> Coord {
		if (!(v[2 * n] > 0.0) || !std::isfinite(v[2 * n])) {
			grad.assign(static_cast<size_t>(dim), 0.0);
			return common::Inf;
		}
		if (adjState != nullptr && pr.useNeighborMaintenance) {
			common::ensureNeighborState(*adjState, v, n, v[2 * n]);
		}
		const std::vector<std::vector<int>>* lists =
			(adjState != nullptr && !adjState->full) ? &adjState->lists : nullptr;
		return augmentedHalfValueAndGradient(v, a, lambda, grad, lists);
	};

	Coord value = eval(x, g);
	for (int iter = 0; iter < maxIter && restMilliSec() > 0; ++iter) {
		if (!std::isfinite(value) || maxAbs(g) <= gradTol) { break; }
		const int m = static_cast<int>(sHist.size());
		std::vector<Coord> alpha(static_cast<size_t>(m), 0.0);
		q = g;
		for (int k = m - 1; k >= 0; --k) {
			alpha[k] = rhoHist[k] * dot(sHist[k], q);
			for (int idx = 0; idx < dim; ++idx) { q[idx] -= alpha[k] * yHist[k][idx]; }
		}
		Coord gamma = 1.0;
		if (m > 0) {
			const Coord yy = dot(yHist[m - 1], yHist[m - 1]);
			if (yy > 0.0) { gamma = dot(sHist[m - 1], yHist[m - 1]) / yy; }
		}
		for (int idx = 0; idx < dim; ++idx) { tmp[idx] = gamma * q[idx]; }
		for (int k = 0; k < m; ++k) {
			const Coord beta = rhoHist[k] * dot(yHist[k], tmp);
			for (int idx = 0; idx < dim; ++idx) {
				tmp[idx] += sHist[k][idx] * (alpha[k] - beta);
			}
		}
		for (int idx = 0; idx < dim; ++idx) { d[idx] = -tmp[idx]; }
		Coord dg = dot(d, g);
		if (!(dg < 0.0)) {
			for (int idx = 0; idx < dim; ++idx) { d[idx] = -g[idx]; }
			dg = dot(d, g);
			sHist.clear();
			yHist.clear();
			rhoHist.clear();
		}
		Coord step = 1.0;
		Coord trialValue = value;
		bool accepted = false;
		if (pr.useHagerZhangLineSearch) {
			accepted = linesearch::hagerZhang(x, d, g, value, eval, pr, restMilliSec,
				xNew, gNew, trialValue, step);
		} else {
			for (int ls = 0; ls < 40 && restMilliSec() > 0; ++ls) {
				for (int idx = 0; idx < dim; ++idx) { xNew[idx] = x[idx] + step * d[idx]; }
				if (!(xNew[2 * n] > 0.0)) { step *= 0.5; continue; }
				trialValue = eval(xNew, gNew);
				if (std::isfinite(trialValue) && trialValue <= value + 1e-4 * step * dg) {
					accepted = true;
					break;
				}
				step *= 0.5;
			}
		}
		if (!accepted) { break; }

		std::vector<Coord> sVec(static_cast<size_t>(dim)), yVec(static_cast<size_t>(dim));
		for (int idx = 0; idx < dim; ++idx) {
			sVec[idx] = xNew[idx] - x[idx];
			yVec[idx] = gNew[idx] - g[idx];
		}
		const Coord sy = dot(sVec, yVec);
		const Coord ss = dot(sVec, sVec);
		const Coord yy = dot(yVec, yVec);
		const Coord curvGuard = 1e-24 * std::sqrt(ss * yy);
		if (sy > curvGuard && sy > 0.0) {
			if (static_cast<int>(sHist.size()) == memory) {
				sHist.erase(sHist.begin());
				yHist.erase(yHist.begin());
				rhoHist.erase(rhoHist.begin());
			}
			sHist.push_back(sVec);
			yHist.push_back(yVec);
			rhoHist.push_back(1.0 / sy);
		} else {
			sHist.clear();
			yHist.clear();
			rhoHist.clear();
		}
		x = xNew;
		g = gNew;
		value = trialValue;
	}
	return value;
}

// One SUMT penalty round with the P1/P2 solver.  A short full-pair coarse L-BFGS stage stabilises
// the local configuration; the fine stage uses the neighbour list with P2 displacement-based
// maintenance (rebuild + retry, then full-pair fallback after `sumtAdjRebuildLimit`).  After the
// fine stage the full pair energy is re-evaluated as an additional safety net.  The caller still
// prices the final layout with the full `capScale` and `verify`.
void minimizeAugmentedRound(std::vector<Coord>& x, const std::vector<Coord>& a, Coord lambda,
	const common::Params& pr, const TimeLeft& restMilliSec, SumtLbfgsHistory& history)
{
	const int n = static_cast<int>(a.size());
	const int fineIter = (pr.sumtLbfgsIter > 0) ? pr.sumtLbfgsIter : pr.sumtInnerIter;
	if (!pr.useSumtAdjacency || !(pr.sumtDCut > 0.0)) {
		minimizeAugmentedLbfgs(x, a, lambda, restMilliSec, fineIter, pr.sumtGradTol, history, pr);
		return;
	}
	const int coarseIter = common::max2(0, pr.sumtCoarseIter);
	if (coarseIter > 0 && restMilliSec() > 0) {
		minimizeAugmentedLbfgs(x, a, lambda, restMilliSec, coarseIter, pr.sumtGradTol, history, pr);
	}
	const int rebuildLimit = common::max2(0, pr.sumtAdjRebuildLimit);
	common::NeighborState state;
	common::initNeighborState(state, x, n, a, x[2 * n], pr.sumtDCut, rebuildLimit,
		pr.sumtAdjMarginFraction);
	std::vector<Coord> scratch;
	for (int guard = 0; guard <= rebuildLimit + 1 && restMilliSec() > 0; ++guard) {
		const Coord neighborValue = minimizeAugmentedLbfgs(x, a, lambda, restMilliSec,
			fineIter, pr.sumtGradTol, history, pr, state.full ? nullptr : &state);
		if (state.full) { return; } // the fine stage already used full pairs after fallback.
		const Coord fullValue = augmentedHalfValueAndGradient(x, a, lambda, scratch, nullptr);
		const Coord eps = 1e-28 * common::max2(1.0, std::fabs(neighborValue));
		if (!(fullValue > neighborValue + eps)) { return; }
		// The neighbour model missed an overlapping pair; discard the history learned from it.
		history.clear();
		if (!common::rebuildNeighborState(state, x, n, x[2 * n])) { break; }
	}
	if (restMilliSec() > 0) {
		minimizeAugmentedLbfgs(x, a, lambda, restMilliSec, fineIter, pr.sumtGradTol, history, pr);
	}
}

// one constraint of the contact system: a circle pair (`type` 0) or a circle-wall contact (1).
struct Contact {
	int type;
	int i;
	int j; // the other circle, or the wall index for a wall contact.
	Coord target;
};

// signed gap of a contact at the given scale.
inline Coord contactGap(const std::vector<Coord>& x, Coord s, const Contact& c) {
	if (c.type == 0) {
		const Coord dx = x[2 * c.i] - x[2 * c.j];
		const Coord dy = x[2 * c.i + 1] - x[2 * c.j + 1];
		return std::sqrt(dx * dx + dy * dy) - c.target * s;
	}
	Coord gx = 0.0;
	Coord gy = 0.0;
	return wallGapAt(x, c.i, c.j, gx, gy) - c.target * s;
}

// constraints that are (nearly) tangent at scale `s`; all four walls are considered.
void collectContacts(const std::vector<Coord>& x, const std::vector<Coord>& a, Coord s, Coord tol,
	std::vector<Contact>& contacts)
{
	const int n = static_cast<int>(a.size());
	Contact c;
	contacts.clear();
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < i; ++j) {
			const Coord dx = x[2 * i] - x[2 * j];
			const Coord dy = x[2 * i + 1] - x[2 * j + 1];
			if (std::sqrt(dx * dx + dy * dy) - (a[i] + a[j]) * s <= tol) {
				c.type = 0;
				c.i = i;
				c.j = j;
				c.target = a[i] + a[j];
				contacts.push_back(c);
			}
		}
		for (int w = 0; w < 4; ++w) {
			Coord gx = 0.0;
			Coord gy = 0.0;
			if (wallGapAt(x, i, w, gx, gy) - a[i] * s <= tol) {
				c.type = 1;
				c.i = i;
				c.j = w;
				c.target = a[i];
				contacts.push_back(c);
			}
		}
	}
}

// move the centers so that every collected contact is satisfied at the frozen scale `s`.
void solveContacts(std::vector<Coord>& x, const std::vector<Coord>& a, Coord s, Coord tol,
	int maxIter, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());
	const int dim = 2 * n;
	std::vector<Contact> contacts;
	collectContacts(x, a, s, tol, contacts);
	const int m = static_cast<int>(contacts.size());
	if (m == 0) { return; }

	std::vector<Coord> r(static_cast<size_t>(m)), jac(static_cast<size_t>(m) * dim);
	std::vector<Coord> H(static_cast<size_t>(dim) * dim), g(dim), step(dim), trial(dim);
	Coord previous = common::Inf;
	for (int iter = 0; iter < maxIter && restMilliSec() > 0; ++iter) {
		Coord norm2 = 0.0;
		for (int k = 0; k < m; ++k) {
			const Contact& c = contacts[k];
			const size_t base = static_cast<size_t>(k) * dim;
			for (int q = 0; q < dim; ++q) { jac[base + q] = 0.0; }
			r[k] = contactGap(x, s, c);
			norm2 += r[k] * r[k];
			if (c.type == 0) {
				const Coord dx = x[2 * c.i] - x[2 * c.j];
				const Coord dy = x[2 * c.i + 1] - x[2 * c.j + 1];
				const Coord dist = std::sqrt(dx * dx + dy * dy);
				if (dist > 0.0) {
					jac[base + 2 * c.i] = dx / dist;
					jac[base + 2 * c.i + 1] = dy / dist;
					jac[base + 2 * c.j] = -dx / dist;
					jac[base + 2 * c.j + 1] = -dy / dist;
				}
			} else {
				Coord gx = 0.0;
				Coord gy = 0.0;
				wallGapAt(x, c.i, c.j, gx, gy);
				jac[base + 2 * c.i] = gx;
				jac[base + 2 * c.i + 1] = gy;
			}
		}
		if (norm2 <= 1e-32) { return; }
		if (!(norm2 < previous * 0.999)) { return; } // no further measurable progress.
		previous = norm2;
		for (int q = 0; q < dim; ++q) {
			for (int c = 0; c < dim; ++c) { H[static_cast<size_t>(q) * dim + c] = 0.0; }
			g[q] = 0.0;
		}
		for (int k = 0; k < m; ++k) {
			const Coord* jr = &jac[static_cast<size_t>(k) * dim];
			for (int q = 0; q < dim; ++q) {
				const Coord jq = jr[q];
				if (jq == 0.0) { continue; }
				g[q] += jq * r[k];
				for (int c = 0; c < dim; ++c) { H[static_cast<size_t>(q) * dim + c] += jq * jr[c]; }
			}
		}
		for (int q = 0; q < dim; ++q) {
			H[static_cast<size_t>(q) * dim + q] += 1e-14;
			step[q] = -g[q];
		}
		if (!solveLinear(H, dim, step)) { return; }
		Coord alpha = 1.0;
		bool accepted = false;
		for (int back = 0; back < 16 && !accepted; ++back, alpha *= 0.5) {
			for (int q = 0; q < dim; ++q) { trial[q] = x[q] + alpha * step[q]; }
			Coord trialNorm2 = 0.0;
			for (int k = 0; k < m; ++k) {
				const Coord gap = contactGap(trial, s, contacts[k]);
				trialNorm2 += gap * gap;
			}
			if (trialNorm2 < norm2) {
				for (int q = 0; q < dim; ++q) { x[q] = trial[q]; }
				accepted = true;
			}
		}
		if (!accepted) { return; }
	}
}

// polish `layout` into the tightest feasible snapshot of its own basin and return that scale.
// A shallow polish only converts the centers into their exact feasible scale (cheap enough to run
// on every candidate); a deep polish additionally runs the SUMT ramp and the contact equations.
Coord exactPolish(common::Layout& layout, const std::vector<Coord>& a, const common::Params& pr,
	const TimeLeft& restMilliSec, bool deep)
{
	const int n = static_cast<int>(a.size());
	Coord bestCap = geom::capScale(layout.p, a);
	if (!(bestCap > 0.0) || n <= 1) { return bestCap; }

	if (!pr.useSumtPolish) { // legacy path, kept so that both polishes can be compared.
		const int iterations = deep ? ((n <= 32) ? 8 : 4) : ((n <= 16) ? 4 : 2);
		const Coord cap = refine(layout, a, 1e-6, restMilliSec, iterations);
		if (cap > layout.s) { layout.s = cap * (1.0 - 1e-15); }
		return cap;
	}

	// Stage 0: residual-only contact solve.  The 5-seed measurements of 2026-12-07 show that this
	// is the stage which actually climbs `cap` out of a jammed snapshot (the SUMT ramp below can
	// stall on some instances), so it runs on every candidate, like the previous implementation.
	if (n <= 32 && restMilliSec() > 0) {
		const int iterations = deep ? 16 : ((n <= 16) ? 4 : 2);
		bestCap = common::max2(bestCap, refine(layout, a, 1e-6, restMilliSec, iterations));
	}
	layout.s = (1.0 - pr.reportSink) * bestCap;
	if (!deep || restMilliSec() <= 0) { return bestCap; }
	if (pr.useSumtLbfgs) {
		if (pr.sumtLbfgsMaxCircles > 0 && n > pr.sumtLbfgsMaxCircles) { return bestCap; }
	} else if (n > pr.exactMaxCircles) {
		return bestCap; // the legacy dense LM still keeps the old size gate.
	}

	std::vector<Coord> x(static_cast<size_t>(2 * n + 1));
	for (int i = 0; i < n; ++i) {
		x[2 * i] = layout.p[i][0];
		x[2 * i + 1] = layout.p[i][1];
	}
	x[2 * n] = bestCap;

	Coord lambda = pr.sumtLambdaInit;
	Coord mu = 1e-4;
	SumtLbfgsHistory lbfgsHistory;
	for (int k = 0; k < pr.sumtRounds && restMilliSec() > 0; ++k) {
		if (pr.useSumtLbfgs) {
			if (!pr.useSumtLbfgsWarmStart) { lbfgsHistory.clear(); }
			minimizeAugmentedRound(x, a, lambda, pr, restMilliSec, lbfgsHistory);
		} else {
			minimizeAugmented(x, a, lambda, restMilliSec, pr.sumtInnerIter, pr.sumtGradTol, mu);
		}
		lambda *= pr.sumtLambdaFactor;
	}

	// The SUMT equilibrium still carries a residual overlap, so the scale it reaches is slightly
	// above the largest feasible one for the moved centers: evaluate those centers exactly and
	// re-solve the contact equations at the exact feasible scale.
	auto centersOf = [&](const std::vector<Coord>& v) {
		common::Positions q(static_cast<size_t>(n));
		for (int i = 0; i < n; ++i) { q[i][0] = v[2 * i]; q[i][1] = v[2 * i + 1]; }
		return q;
	};
	common::Positions polished = centersOf(x);
	Coord polishedCap = geom::capScale(polished, a);
	if (polishedCap > 0.0 && pr.contactIter > 0 && restMilliSec() > 0
		&& (pr.contactMaxCircles <= 0 || n <= pr.contactMaxCircles)) {
		solveContacts(x, a, polishedCap * (1.0 - pr.reportSink), pr.contactTol, pr.contactIter, restMilliSec);
		common::Positions rebalanced = centersOf(x);
		const Coord rebalancedCap = geom::capScale(rebalanced, a);
		if (rebalancedCap > polishedCap) {
			polishedCap = rebalancedCap;
			polished = rebalanced;
		}
	}
	if (polishedCap > bestCap) {
		bestCap = polishedCap;
		layout.p = polished;
		// Climb again from the SUMT result: the two stages repair different defects, and this
		// alternation is cheap next to a whole extra search iteration.
		if (n <= 32 && restMilliSec() > 0) {
			bestCap = common::max2(bestCap, refine(layout, a, 1e-6, restMilliSec, 8));
		}
	}
	layout.s = (1.0 - pr.reportSink) * bestCap;
	return bestCap;
}

} // namespace fit


// ------------------------------ collision : event driven billiards ---------------------------
namespace collision {

const Coord TimeEps = 1e-12;        // tolerance of a non negative event time.
const Coord RateEps = 1e-12;        // closing rate threshold of a contact.
const Coord BoxEps = 1e-9;          // conservative margin of a swept box around a moving circle.
const Coord TouchEps = 1e-9;        // gap tolerance of a contact.
const Coord PenetrationTol = 1e-6;  // penetration that aborts a segment.
const Coord CoincidentDist = 1e-12; // centers closer than this are treated as coincident.

enum EventType { NoEvent = -1, CirclePair = 0, CircleWall = 1 };

struct Event {
	EventType type;
	int i;
	int j;
	Coord t;

	Event() : type(NoEvent), i(0), j(0), t(common::Inf) {}
};

struct Sim {
	common::Positions p; // centers.
	std::vector<Coord2d> v; // velocities.
	Coord s; // common scale.

	Sim() : s(0.0) {}
};

enum SegmentStatus { SegmentFinished = 0, SegmentBlocked = 1, SegmentFailed = 2 };

struct SegmentResult {
	common::Layout safe; // last verified feasible snapshot.
	SegmentStatus status;
	int events;

	SegmentResult() : status(SegmentFinished), events(0) {}
};

// inward unit normal of wall `w` (0: left, 1: right, 2: bottom, 3: top).
inline void wallNormal(int w, Coord& nx, Coord& ny) {
	switch (w) {
	case 0: nx = 1.0; ny = 0.0; break;
	case 1: nx = -1.0; ny = 0.0; break;
	case 2: nx = 0.0; ny = 1.0; break;
	default: nx = 0.0; ny = -1.0; break;
	}
}

// distance from the center of circle `i` to wall `w`.
inline Coord wallDistance(const common::Positions& p, int i, int w) {
	switch (w) {
	case 0: return p[i][0];
	case 1: return 1.0 - p[i][0];
	case 2: return p[i][1];
	default: return 1.0 - p[i][1];
	}
}

// whether the pair really enters a closing contact at time `t`.
inline bool acceptContact(Coord t, Coord dx, Coord dy, Coord wx, Coord wy, Coord R, Coord G) {
	if (!(t >= -TimeEps)) { return false; } // also rejects NaN.
	if (t < 0.0) { t = 0.0; }
	const Coord qx = dx + t * wx;
	const Coord qy = dy + t * wy;
	const Coord dist = std::sqrt(qx * qx + qy * qy);
	if (dist <= CoincidentDist) { return false; }
	const Coord u = (qx * wx + qy * wy) / dist - G; // gap closing rate at the contact.
	if (u >= -RateEps) { return false; }
	return ((dist - (R + G * t)) <= TouchEps);
}

// time of the next circle-circle contact, `common::Inf` if there is none.
Coord pairContactTime(const Sim& sim, const std::vector<Coord>& a, Coord g, int i, int j) {
	const Coord dx = sim.p[i][0] - sim.p[j][0];
	const Coord dy = sim.p[i][1] - sim.p[j][1];
	const Coord wx = sim.v[i][0] - sim.v[j][0];
	const Coord wy = sim.v[i][1] - sim.v[j][1];
	const Coord ab = a[i] + a[j];
	const Coord R = ab * sim.s;
	const Coord G = ab * g;

	const Coord speed2 = wx * wx + wy * wy;
	if (speed2 + G * G <= 0.0) { return common::Inf; }

	const Coord A = speed2 - G * G;
	const Coord B = dx * wx + dy * wy - R * G;
	const Coord C = dx * dx + dy * dy - R * R;

	if (std::fabs(A) <= 1e-12 * (speed2 + G * G)) { // almost linear expansion.
		if (B == 0.0) { return common::Inf; }
		const Coord t = -C / (2.0 * B);
		return acceptContact(t, dx, dy, wx, wy, R, G) ? common::max2(t, 0.0) : common::Inf;
	}
	const Coord D = B * B - A * C;
	if (D < 0.0) { return common::Inf; }
	const Coord sq = std::sqrt(D);
	Coord t1 = (-B - sq) / A;
	Coord t2 = (-B + sq) / A;
	if (t2 < t1) { const Coord t = t1; t1 = t2; t2 = t; }
	if (acceptContact(t1, dx, dy, wx, wy, R, G)) { return common::max2(t1, 0.0); }
	if (acceptContact(t2, dx, dy, wx, wy, R, G)) { return common::max2(t2, 0.0); }
	return common::Inf;
}

// time of the next circle-wall contact, `common::Inf` if there is none.
Coord wallContactTime(const Sim& sim, const std::vector<Coord>& a, Coord g, int i, int w) {
	Coord nx, ny;
	wallNormal(w, nx, ny);
	const Coord h = wallDistance(sim.p, i, w) - a[i] * sim.s;
	const Coord u = nx * sim.v[i][0] + ny * sim.v[i][1] - a[i] * g;
	if (u >= -RateEps) { return common::Inf; }
	const Coord t = -h / u;
	if (t < -TimeEps) { return common::Inf; }
	return common::max2(t, 0.0);
}

struct SweptBox {
	Coord minX, maxX, minY, maxY;
	int circle;
};

using CirclePairs = std::vector<std::vector<int>>;

void buildPairs(const Sim& sim, const std::vector<Coord>& a, Coord g, Coord horizon,
	bool useSweptBoxes, std::vector<SweptBox>& boxes, CirclePairs& pairs)
{
	const int n = static_cast<int>(a.size());
	for (auto& neighbors : pairs) { neighbors.clear(); }
	if (!useSweptBoxes) {
		for (int i = 0; i < n; ++i) {
			for (int j = 0; j < i; ++j) { pairs[i].push_back(j); }
		}
		return;
	}
	const Coord endScale = sim.s + horizon * g;
	for (int i = 0; i < n; ++i) {
		const Coord x = sim.p[i][0], y = sim.p[i][1];
		const Coord endX = x + horizon * sim.v[i][0];
		const Coord endY = y + horizon * sim.v[i][1];
		const Coord radius = a[i] * endScale + BoxEps;
		boxes[i] = {common::min2(x, endX) - radius, common::max2(x, endX) + radius,
			common::min2(y, endY) - radius, common::max2(y, endY) + radius, i};
	}
	std::sort(boxes.begin(), boxes.end(), [](const SweptBox& a, const SweptBox& b) {
		return a.minX < b.minX;
	});
	for (int k = 0; k < n; ++k) {
		const SweptBox& aBox = boxes[k];
		for (int l = k + 1; l < n && boxes[l].minX <= aBox.maxX; ++l) {
			const SweptBox& bBox = boxes[l];
			if (bBox.minY > aBox.maxY || aBox.minY > bBox.maxY) { continue; }
			const int i = (std::max)(aBox.circle, bBox.circle);
			const int j = (std::min)(aBox.circle, bBox.circle);
			pairs[i].push_back(j);
		}
	}
	for (auto& neighbors : pairs) { std::sort(neighbors.begin(), neighbors.end()); }
}

Event scanEvent(const Sim& sim, const std::vector<Coord>& a, Coord g,
	Coord horizon, const CirclePairs& pairs)
{
	Event ev;
	for (int i = 0; i < static_cast<int>(a.size()); ++i) {
		for (int w = 0; w < 4; ++w) {
			const Coord t = wallContactTime(sim, a, g, i, w);
			if (t <= horizon && t < ev.t) { ev.t = t; ev.type = CircleWall; ev.i = i; ev.j = w; }
		}
		for (int j : pairs[i]) {
			const Coord t = pairContactTime(sim, a, g, i, j);
			if (t <= horizon && t < ev.t) { ev.t = t; ev.type = CirclePair; ev.i = i; ev.j = j; }
		}
	}
	return ev;
}

// resolve all still closing contacts of the current instant (Gauss-Seidel sweeps);
// Also checks the predicted pairs and all walls for penetration after each advance.
SegmentStatus resolveBatch(Sim& sim, const std::vector<Coord>& a, Coord g, const CirclePairs& pairs, bool atEvent, int maxIter) {
	const int n = static_cast<int>(a.size());
	for (int iter = 0; iter < maxIter; ++iter) {
		bool changed = false;
		for (int i = 0; i < n; ++i) {
			for (int j : pairs[i]) {
				Coord dx = sim.p[i][0] - sim.p[j][0];
				Coord dy = sim.p[i][1] - sim.p[j][1];
				const Coord dist = std::sqrt(dx * dx + dy * dy);
				const Coord ab = a[i] + a[j];
				const Coord gap = dist - ab * sim.s;
				if (!(gap >= -PenetrationTol)) { return SegmentFailed; }
				if (!atEvent || gap > TouchEps) { continue; }
				Coord nx, ny;
				if (dist <= CoincidentDist) { // separate coincident centers along a fixed direction.
					const Coord ang = common::TwoPi * (0.7548776662 * i + 0.5698402910 * j);
					nx = std::cos(ang);
					ny = std::sin(ang);
				} else {
					nx = dx / dist;
					ny = dy / dist;
				}
				const Coord u = nx * (sim.v[i][0] - sim.v[j][0]) + ny * (sim.v[i][1] - sim.v[j][1]) - ab * g;
				if (u >= -RateEps) { continue; }
				sim.v[i][0] -= u * nx; sim.v[i][1] -= u * ny;
				sim.v[j][0] += u * nx; sim.v[j][1] += u * ny;
				changed = true;
			}
			for (int w = 0; w < 4; ++w) {
				Coord nx, ny;
				wallNormal(w, nx, ny);
				const Coord h = wallDistance(sim.p, i, w) - a[i] * sim.s;
				if (!(h >= -PenetrationTol)) { return SegmentFailed; }
				if (!atEvent || h > TouchEps) { continue; }
				const Coord u = nx * sim.v[i][0] + ny * sim.v[i][1] - a[i] * g;
				if (u >= -RateEps) { continue; }
				sim.v[i][0] -= 2.0 * u * nx;
				sim.v[i][1] -= 2.0 * u * ny;
				changed = true;
			}
		}
		if (!changed) { return SegmentFinished; }
	}
	return SegmentBlocked;
}

// Tighten the last state that passed the local checks into a feasible snapshot.
void finishSegment(SegmentResult& res, const common::Layout& start, const std::vector<Coord>& a,
	const common::Params& pr)
{
	const Coord cap = geom::capScale(res.safe.p, a);
	if (cap > 0.0) {
		res.safe.s = common::min2(res.safe.s, (1.0 - pr.eta) * cap);
	} else {
		res.safe = start;
	}
}

// one simulated segment: free flight with scale growth `g` interrupted by elastic contacts.
// `fullScan` disables the swept-box filter and is used to redo a failed segment.
SegmentResult billiards(const common::Layout& start, const std::vector<Coord>& a, Coord g,
	Coord duration, int maxEvents, common::Rng& rng, const common::Params& pr, Coord sMax,
	const TimeLeft& restMilliSec, bool fullScan = false)
{
	const int n = static_cast<int>(a.size());
	SegmentResult res;
	res.safe = start;
	if (n <= 0) { return res; }

	Sim sim;
	sim.p = start.p;
	sim.s = start.s;
	sim.v.resize(n);
	for (int i = 0; i < n; ++i) {
		const Coord ang = rng.randomIn(0.0, common::TwoPi);
		sim.v[i][0] = std::cos(ang);
		sim.v[i][1] = std::sin(ang);
	}

	std::vector<SweptBox> boxes(n);
	CirclePairs pairs(n);
	const bool useBoxes = pr.useSweptBoxes && !fullScan;
	if (!useBoxes) { buildPairs(sim, a, g, 0.0, false, boxes, pairs); }
	const int maxBatchIter = (4 * n > 64) ? (4 * n) : 64;
	Coord t = 0.0;
	int zeroRun = 0;

	while (t < duration && res.events < maxEvents && restMilliSec() > 0) {
		Coord horizon = duration - t;
		if (g > 0.0) { horizon = common::min2(horizon, (sMax - sim.s) / g); }
		if (useBoxes) {
			// Keep the fastest swept disk from crossing a large part of the box.
			Coord maxSpeed = 0.0;
			for (const Coord2d& v : sim.v) {
				maxSpeed = common::max2(maxSpeed, common::max2(std::fabs(v[0]), std::fabs(v[1])));
			}
			if (maxSpeed + g > 0.0) { horizon = common::min2(horizon, 0.05 / (maxSpeed + g)); }
		}
		if (!(horizon > 0.0)) { break; }

		if (useBoxes) { buildPairs(sim, a, g, horizon, true, boxes, pairs); }
		const Event ev = scanEvent(sim, a, g, horizon, pairs);
		const bool atEvent = ev.type != NoEvent;
		const Coord dt = atEvent ? ev.t : horizon;
		if (t + dt > t) {
			for (int i = 0; i < n; ++i) {
				sim.p[i][0] += sim.v[i][0] * dt;
				sim.p[i][1] += sim.v[i][1] * dt;
			}
			sim.s += g * dt;
			t += dt;
			zeroRun = 0;
		} else if (++zeroRun > pr.zeroEventLimit) {
			res.status = SegmentBlocked;
			finishSegment(res, start, a, pr);
			return res;
		}

		res.status = resolveBatch(sim, a, g, pairs, atEvent, maxBatchIter);
		if (res.status != SegmentFinished) { finishSegment(res, start, a, pr); return res; }
		if (atEvent) { ++res.events; }
		// Remember the latest state that passed the local checks; it is tightened on return.
		res.safe.p = sim.p;
		res.safe.s = sim.s;
	}

	const Coord cap = geom::capScale(sim.p, a);
	if (cap > 0.0 && cap >= sim.s - PenetrationTol) {
		res.safe.p = sim.p;
		res.safe.s = common::min2(sim.s, (1.0 - pr.eta) * cap);
	} else {
		finishSegment(res, start, a, pr);
		res.status = SegmentFailed;
	}
	return res;
}

} // namespace collision


// ------------------------------ basin : perturbation and basin hopping ------------------------
namespace basin {

// move a random subset of circles by an amplitude proportional to their normalized radius.
common::Layout perturbLayout(const common::Layout& l, const std::vector<Coord>& a,
	common::Rng& rng, Coord alpha, const std::vector<char>& sel)
{
	const int n = static_cast<int>(a.size());
	common::Positions q = l.p;
	for (int i = 0; i < n; ++i) {
		if (sel[i] == 0) { continue; }
		const Coord ang = rng.randomIn(0.0, common::TwoPi);
		const Coord d = alpha * a[i] * l.s;
		q[i][0] += d * std::cos(ang);
		q[i][1] += d * std::sin(ang);
	}
	return common::Layout(q, l.s);
}

common::Layout shrinkLayout(const common::Layout& cur, int failures, const common::Params& pr) {
	const Coord shrink = common::min2(pr.shrinkMax, pr.shrinkBase + pr.shrinkStep * failures);
	return common::Layout(cur.p, (1.0 - shrink) * cur.s);
}

// Try random displacements at the reduced scale with amplitude backoff.
common::Layout randomPerturb(const common::Layout& cur, const common::Layout& shrunk, const std::vector<Coord>& a,
	common::Rng& rng, int failures, const common::Params& pr, const TimeLeft& restMilliSec)
{
	const int n = static_cast<int>(a.size());

	Coord alpha = pr.alphaBase + pr.alphaFailStep * failures;
	if (alpha > pr.alphaMax) { alpha = pr.alphaMax; }

	const bool global = (rng.random01() < pr.globalPerturbProb);
	std::vector<char> sel(n, 0);
	if (global) {
		for (int i = 0; i < n; ++i) { sel[i] = 1; }
	} else {
		int k = 1 + rng.randomInt((n / 4 > 1) ? (n / 4) : 1);
		if (k > n) { k = n; }
		for (int t = 0; t < k; ++t) { sel[rng.randomInt(n)] = 1; }
	}
	Coord amp = global ? (alpha * pr.globalAlphaScale) : alpha;

	for (int attempt = 0; attempt < pr.perturbAttempts && restMilliSec() > 0; ++attempt) {
		common::Layout cand = perturbLayout(cur, a, rng, amp, sel);
		if (shrunk.s <= (1.0 - pr.eta) * geom::capScale(cand.p, a)) {
			cand.s = shrunk.s;
			return cand;
		}
		amp *= 0.5;
	}
	return shrunk;
}

// Keep the best verified snapshot across mixing and growth segments.
common::Layout compact(const common::Layout& start, const std::vector<Coord>& a,
	common::Rng& rng, const common::Params& pr, Coord sMax, const TimeLeft& restMilliSec, bool mix)
{
	const int eventBudget = pr.eventPerCircle * static_cast<int>(a.size());
	common::Layout state = start;
	common::Layout localBest = start;
	if (mix && restMilliSec() > 0) {
		state = collision::billiards(state, a, 0.0, pr.mixDuration, eventBudget,
			rng, pr, sMax, restMilliSec).safe;
		if (state.s > localBest.s) { localBest = state; }
	}

	Coord g = pr.kappa * start.s;
	int stalls = 0;
	for (int k = 0; k < pr.maxGrowthSegments && restMilliSec() > 0; ++k) {
		if (localBest.s >= sMax * (1.0 - pr.boundTol)) { break; }
		collision::SegmentResult seg = collision::billiards(state, a, g, pr.segDuration,
			eventBudget, rng, pr, sMax, restMilliSec);
		if (seg.status != collision::SegmentFinished && restMilliSec() > 0) {
			// Redo the failed segment once from its last verified snapshot with the full
			// circle-pair scan (docs/alg1-opt.md, section 3).
			const collision::SegmentResult retry = collision::billiards(seg.safe, a, g, pr.segDuration,
				eventBudget, rng, pr, sMax, restMilliSec, true);
			if (retry.safe.s > seg.safe.s) { seg.safe = retry.safe; }
			seg.status = retry.status;
		}
		const bool improved = (seg.safe.s > state.s);
		if (improved) { state = seg.safe; }
		if (state.s > localBest.s) {
			localBest = state;
			stalls = 0;
		} else if (++stalls >= pr.stallLimit) {
			break;
		}
		// Grow fast while segments make progress; slow down on stalls or blockage so that the
		// remaining segments refine the layout instead of growing it.
		if (seg.status != collision::SegmentFinished || !improved) { g *= 0.5; }
	}
	return localBest;
}

// Mechanism C is an iterated outer loop.  Each trial is one independent multi-start:
// random centers in the current best container -> fixed-scale threshold search -> container
// adjustment (deep SUMT + contact solve) -> verified report.  A successful adjustment resets
// the loop to the new best; an unsuccessful one switches URP/SRP before the next random start.

struct FixedScaleBudget {
	int iterations;
	int noImprove;
};

struct FixedScaleResult {
	common::Positions p;
	Coord energy;
	bool feasible;

	FixedScaleResult() : energy(common::Inf), feasible(false) {}
};

// Paper 2 uses MaxIter=1000 total DTS iterations; paper 1 stops after 400 consecutive
// non-improving rounds.  Small instances retain the historical 40/20 values.  From n=9 to 32
// the budget is interpolated to those paper values; very short C bursts also keep 40/20.
FixedScaleBudget fixedScaleBudget(const common::Params& pr, int n, long long remainingMs) {
	FixedScaleBudget budget;
	budget.iterations = pr.energyInnerIter;
	budget.noImprove = pr.energyInnerNoImprove;
	if (n < pr.energyAdaptiveMinCircles || remainingMs < pr.energyAdaptiveMinTimeMs) {
		return budget;
	}
	Coord fraction = 1.0;
	if (pr.energyAdaptiveFullCircles > pr.energyAdaptiveMinCircles) {
		fraction = static_cast<Coord>(n - pr.energyAdaptiveMinCircles + 1)
			/ static_cast<Coord>(pr.energyAdaptiveFullCircles - pr.energyAdaptiveMinCircles + 1);
		fraction = common::max2(0.0, common::min2(1.0, fraction));
	}
	const int maxIter = (pr.energyInnerIterMax > budget.iterations)
		? pr.energyInnerIterMax : budget.iterations;
	const int maxNoImprove = (pr.energyInnerNoImproveMax > budget.noImprove)
		? pr.energyInnerNoImproveMax : budget.noImprove;
	budget.iterations = static_cast<int>(std::lround(budget.iterations
		+ (maxIter - budget.iterations) * fraction));
	budget.noImprove = static_cast<int>(std::lround(budget.noImprove
		+ (maxNoImprove - budget.noImprove) * fraction));
	return budget;
}

FixedScaleResult thresholdSearchAtScale(const std::vector<Coord>& a,
	const common::Positions& initial, Coord sTarget, common::Rng& rng,
	const common::Params& pr, const TimeLeft& restMilliSec,
	bool& useSrpNow, long long& srpT)
{
	const int n = static_cast<int>(a.size());
	const Coord feasibleTol = pr.energyFeasibleTol * sTarget * sTarget;
	auto localMinimize = [&](common::Positions& p) {
		if (pr.useTwoStageLocal && n >= pr.twoStageMinCircles) {
			return energy::minimizeOverlapTwoStage(p, a, sTarget, restMilliSec,
				pr.energyLocalIter, pr.twoStageCoarseGradTol,
				pr.twoStageFineGradTol, pr.twoStageDCut, pr);
		}
		return energy::minimizeOverlap(p, a, sTarget, restMilliSec,
			pr.energyLocalIter, pr.energyGradTol * sTarget, pr);
	};

	FixedScaleResult result;
	common::Positions current = initial;
	Coord currentE = (restMilliSec() > 0)
		? localMinimize(current) : energy::overlapEnergy(current, a, sTarget);
	result.p = current;
	result.energy = currentE;
	result.feasible = (currentE <= feasibleTol);
	if (result.feasible || restMilliSec() <= 0) { return result; }

	const FixedScaleBudget budget = fixedScaleBudget(pr, n, restMilliSec());
	Coord energyTheta = pr.energyThetaInitial;
	int accepted = 0;
	int rejected = 0;
	int noImprove = 0;
	for (int it = 0; it < budget.iterations && restMilliSec() > 0; ++it) {
		common::Positions trial = current;
		if (useSrpNow) {
			const Coord eta = pr.srpEtaMin + 0.5 * (pr.srpEtaMax - pr.srpEtaMin)
				* (1.0 + std::sin(common::TwoPi * static_cast<Coord>(srpT)
					/ static_cast<Coord>((pr.srpPeriod > 0) ? pr.srpPeriod : 1)));
			energy::sequentialRandomPerturb(trial, a, sTarget, eta,
				pr.srpImax, pr.srpSteps, pr.srpSigma, pr.srpBeta, rng, restMilliSec);
		} else {
			const Coord amp = pr.energyPerturb * sTarget;
			for (int i = 0; i < n; ++i) {
				trial[i][0] += rng.randomIn(-amp, amp);
				trial[i][1] += rng.randomIn(-amp, amp);
			}
		}
		++srpT;
		if (restMilliSec() <= 0) { break; }
		const Coord trialE = localMinimize(trial);
		const Coord deltaE = trialE - currentE;
		const Coord threshold = energyTheta * sTarget * sTarget;
		if (deltaE < threshold && deltaE != 0.0) {
			current = trial;
			currentE = trialE;
			++accepted;
		} else {
			++rejected;
		}
		energyTheta = accepted > pr.acceptRejectRatio * rejected
			? energyTheta * pr.energyThetaFactor
			: energyTheta / pr.energyThetaFactor;
		energyTheta = common::max2(pr.energyThetaMin,
			common::min2(energyTheta, pr.energyThetaMax));

		if (trialE < result.energy) {
			result.energy = trialE;
			result.p = trial;
			noImprove = 0;
		} else if (++noImprove >= budget.noImprove) {
			break;
		}
		if (result.energy <= feasibleTol) {
			result.feasible = true;
			break;
		}
	}
	return result;
}

void fullEnergySearch(const std::vector<Coord>& a, common::Layout& best, common::Rng& rng,
	const common::Params& pr, Coord rMax, const TimeLeft& restMilliSec,
	const std::function<bool(const common::Layout&, CenterCoords&)>& verify,
	const ReportNewOptima& report)
{
	const int n = static_cast<int>(a.size());
	const Coord sMax = geom::scaleUpperBound(a);
	if (n <= 1) { return; }
	bool useSrpNow = false; // the paper starts with URP (Flag = 1).
	long long srpT = 0;
	bool warmStart = true; // after an improvement keep the best basin; then sample independently.
	const long long sliceStart = restMilliSec();
	long long trialCapMs = 0;
	if (sliceStart > 0 && n >= pr.energyTrialBudgetMinCircles
		&& pr.energyTrialBudgetFraction > 0.0) {
		const Coord fraction = common::min2(1.0, pr.energyTrialBudgetFraction);
		trialCapMs = static_cast<long long>(fraction * static_cast<Coord>(sliceStart));
		if (trialCapMs < pr.energyTrialMinMs) { trialCapMs = pr.energyTrialMinMs; }
		if (trialCapMs > sliceStart) { trialCapMs = sliceStart; }
	}

	while (restMilliSec() > 0 && best.s < sMax * (1.0 - pr.boundTol)) {
		// The fixed-scale threshold search works in the current best container.  It does not
		// raise the target itself: only AdjustContainer (deep SUMT + contacts below) may turn
		// a newly sampled feasible basin into a larger feasible scale.
		const Coord sTarget = best.s;
		if (!(sTarget > 0.0)) { break; }
		common::Positions initial;
		const bool randomStart = !warmStart && (pr.energyRandomStartProb > 0.0
			&& rng.random01() < pr.energyRandomStartProb);
		warmStart = false;
		if (randomStart) {
			initial.resize(static_cast<size_t>(n));
			for (int i = 0; i < n; ++i) {
				const Coord margin = a[i] * sTarget;
				if (margin < 0.5) {
					initial[i][0] = rng.randomIn(margin, 1.0 - margin);
					initial[i][1] = rng.randomIn(margin, 1.0 - margin);
				} else {
					initial[i][0] = 0.5;
					initial[i][1] = 0.5;
				}
			}
		} else {
			initial = best.p;
		}

		const long long trialStart = restMilliSec();
		TimeLeft trialTime = restMilliSec;
		if (trialCapMs > 0) {
			const long long allowed = common::min2(trialCapMs, trialStart);
			const long long stopAt = trialStart - allowed;
			trialTime = [&restMilliSec, stopAt]() { return restMilliSec() - stopAt; };
		}
		const FixedScaleResult result = thresholdSearchAtScale(a, initial, sTarget, rng, pr,
			trialTime, useSrpNow, srpT);
		// Do not lose a candidate just because this trial used its whole slice.  Pricing it is
		// O(n^2); if the overall slice has also expired only cap pricing is performed here.
		const Coord cap = geom::capScale(result.p, a);
		if (cap > 0.0 && (result.feasible || cap > best.s)) {
			common::Layout candidate(result.p, cap);
			// P0-1: adjust the container after every successful threshold search.  The deep
			// SUMT/contact polish is the square-container counterpart of paper 1 algorithm 5
			// and paper 2 algorithm 4.  It is verified before the best snapshot is replaced.
			fit::exactPolish(candidate, a, pr, restMilliSec, restMilliSec() > 0);
			CenterCoords output;
			if (candidate.s > best.s && verify(candidate, output)) {
				best = candidate;
				report(output, rMax / best.s);
				warmStart = true;
				if (restMilliSec() <= 0) { break; }
				continue;
			}
		}
		if (restMilliSec() <= 0) { break; }
		// The trial did not improve the best container.  Paper 1 switches the perturbation
		// type after such a failure; the next outer pass is an independent random start.
		if (pr.useSrp) { useSrpNow = !useSrpNow; }
	}
}

// P2: independent density-based multi-start candidates (paper 2 section 3.3, paper 3 section f).
// Both start from the unit-square density conversion s0 = sqrt(phi0 / (pi sum a_i^2)).
//  * RSA: place circles from largest to smallest at random non-overlapping centers; a failed
//    trial shrinks the scale by `rsaShrinkFactor` and retries.
//  * Random packing: sample overlapping centers at `randomPackDensity`, relax them at the fixed
//    scale with L-BFGS and price the result with `capScale` to obtain a feasible start.
common::Layout rsaStartLayout(const std::vector<Coord>& a, const common::Params& pr,
	common::Rng& rng, const TimeLeft& restMilliSec, bool& ok)
{
	ok = false;
	common::Layout start;
	Coord scale = geom::densityScale(a, pr.rsaDensity);
	if (!(scale > 0.0)) { return start; }
	scale = common::min2(scale, geom::scaleUpperBound(a));
	Coord shrink = pr.rsaShrinkFactor;
	if (!std::isfinite(shrink) || !(shrink > 0.0) || shrink >= 1.0) { shrink = 0.85; }
	const int trials = common::max2(1, pr.rsaMaxTrials);
	for (int trial = 0; trial < trials && restMilliSec() > 0; ++trial) {
		if (geom::rsaLayout(a, rng, scale, pr.rsaAttemptsPerCircle, restMilliSec, start)) {
			ok = true;
			break;
		}
		scale *= shrink;
	}
	return start;
}

common::Layout randomPackStartLayout(const std::vector<Coord>& a, const common::Params& pr,
	common::Rng& rng, const TimeLeft& restMilliSec, bool& ok)
{
	ok = false;
	common::Layout start;
	Coord scale = geom::densityScale(a, pr.randomPackDensity);
	if (!(scale > 0.0)) { return start; }
	scale = common::min2(scale, geom::scaleUpperBound(a));
	start = geom::randomPackingLayout(a, rng, scale);
	energy::minimizeOverlap(start.p, a, scale, restMilliSec, pr.randomPackLocalIter,
		pr.energyGradTol * scale, pr);
	const Coord cap = geom::capScale(start.p, a);
	if (!(cap > 0.0) || !std::isfinite(cap)) { return start; }
	start.s = (1.0 - pr.eta) * cap;
	ok = true;
	return start;
}

void hop(const std::vector<Coord>& a, common::Rng& rng, const common::Params& pr, Coord rMax,
	const TimeLeft& restMilliSec, const std::function<bool(const common::Layout&, CenterCoords&)>& verify,
	const ReportNewOptima& report)
{
	const int n = static_cast<int>(a.size());
	const Coord sMax = geom::scaleUpperBound(a);
	const TimeLeft searchTimeLeft = [&]() { return restMilliSec() - pr.timeMarginMs; };
	common::Layout base = geom::tighten(geom::rowLayout(a, rng, false), a, pr.eta);
	fit::exactPolish(base, a, pr, searchTimeLeft, false); // report the exact feasible side of the start.
	CenterCoords output;
	if (!verify(base, output)) { return; }

	common::Layout current = base;
	common::Layout best = base;
	auto updateBest = [&](const common::Layout& candidate) {
		const Coord side = rMax / candidate.s;
		if (!(side < rMax / best.s)) { return false; }
		best = candidate;
		report(output, side);
		return true;
	};
	// Polish a layout before it is compared, so that candidates which only become competitive
	// after removing their residual gap are not discarded.  Every candidate gets the exact
	// feasible scale of its centers; the deep polish (SUMT + contact equations) is reserved for
	// the final snapshot because it costs `O(n^3)` per penalty round.
	auto polish = [&](common::Layout& layout, bool deep, const TimeLeft& budget) {
		if (budget() <= 0) { return; }
		fit::exactPolish(layout, a, pr, budget, deep);
	};
	report(output, rMax / base.s);
	if (searchTimeLeft() > 0 && best.s < sMax * (1.0 - pr.boundTol)) {
		common::Layout initial = compact(base, a, rng, pr, sMax, searchTimeLeft, true);
		polish(initial, false, searchTimeLeft);
		if (verify(initial, output)) {
			current = initial;
			updateBest(initial);
		}
	}

	// P2: alternate the two density-based starts (RSA then random packing) on every request.
	int densityStartCount = 0;
	auto nextDensityStart = [&](const TimeLeft& budget, bool& ok) -> common::Layout {
		ok = false;
		const bool useRsa = ((densityStartCount % 2) == 0);
		++densityStartCount;
		return useRsa ? rsaStartLayout(a, pr, rng, budget, ok)
			: randomPackStartLayout(a, pr, rng, budget, ok);
	};
	if (pr.useRsaInit && pr.rsaInitCandidates > 0) {
		for (int k = 0; k < pr.rsaInitCandidates && searchTimeLeft() > 0
			&& best.s < sMax * (1.0 - pr.boundTol); ++k) {
			bool ok = false;
			const common::Layout start = nextDensityStart(searchTimeLeft, ok);
			if (!ok) { continue; }
			common::Layout candidate = compact(start, a, rng, pr, sMax, searchTimeLeft, true);
			polish(candidate, false, searchTimeLeft);
			if (verify(candidate, output)) {
				if (candidate.s > current.s) { current = candidate; }
				updateBest(candidate);
			}
		}
	}

	// Split the remaining search budget between basin hopping and fixed-scale energy search.
	long long energyReserve = 0;
	const long long phaseStart = searchTimeLeft();
	const bool energyEnabled = pr.useFullEnergySearch && a.size() > 1 && phaseStart > 1000;
	long long burstBudgetLeft = 0;
	if (energyEnabled) {
		Coord fraction = pr.energySearchFraction;
		if (n >= pr.energyAdaptiveMinCircles) {
			fraction = common::max2(fraction, pr.energyLargeSearchFraction);
		}
		fraction = common::max2(0.0, common::min2(0.9, fraction));
		energyReserve = static_cast<long long>(fraction * static_cast<Coord>(phaseStart));
		const Coord burstFraction = common::max2(0.0, common::min2(0.9, pr.energyBurstBudgetFraction));
		burstBudgetLeft = static_cast<long long>(burstFraction * static_cast<Coord>(phaseStart));
	}
	const TimeLeft mainTimeLeft = [&]() { return searchTimeLeft() - energyReserve; };

	int failures = 0;
	int accepted = 0;
	int rejected = 0;
	int gapIdle = 0;
	bool useGap = false;
	Coord theta = pr.thetaInitial;
	Coord energyTheta = pr.energyThetaInitial;
	while (mainTimeLeft() > 0 && best.s < sMax * (1.0 - pr.boundTol)) {
		if (failures >= pr.restartLimit || gapIdle >= pr.gapRestartLimit) {
			// gap jumps stopped paying off: start a new search from a fresh layout.  With
			// `rsaRestartProb` the P2 density-based start replaces the legacy restart layout.
			const bool densityRestart = pr.useRsaInit && pr.rsaRestartProb > 0.0
				&& rng.random01() < pr.rsaRestartProb;
			bool densityOk = false;
			common::Layout start;
			if (densityRestart) { start = nextDensityStart(mainTimeLeft, densityOk); }
			if (!densityRestart || !densityOk) {
				start = geom::restartLayout(a, rng, 0.9 * best.s, mainTimeLeft);
			}
			common::Layout candidate = compact(start, a, rng, pr, sMax, mainTimeLeft, true);
			polish(candidate, false, mainTimeLeft);
			if (verify(candidate, output)) {
				current = candidate;
				updateBest(candidate);
			} else if (verify(start, output)) {
				current = start;
				updateBest(start);
			} else {
				current = best;
			}
			failures = accepted = rejected = 0;
			gapIdle = 0;
			useGap = false;
			theta = pr.thetaInitial;
			energyTheta = pr.energyThetaInitial;
			continue;
		}

		common::Layout start = shrinkLayout(current, failures, pr);
		bool jumped = false;
		if (useGap && pr.useVoidMoves) {
			jumped = moves::jumpIntoVoid(start, current, a, pr, rng, mainTimeLeft);
			if (!jumped) { jumped = moves::swapCircles(start, current, a, pr, rng, mainTimeLeft); }
			if (!jumped) { jumped = moves::cyclicShift(start, current, a, pr, rng, mainTimeLeft); }
		}
		if (!jumped && useGap) { jumped = geom::jumpToGap(start, current, a, rng, mainTimeLeft); }
		if (!jumped) { start = randomPerturb(current, start, a, rng, failures, pr, mainTimeLeft); }
		common::Layout candidate = compact(start, a, rng, pr, sMax, mainTimeLeft, !jumped);
		polish(candidate, false, mainTimeLeft);
		if (verify(candidate, output)) {
			if (pr.useEnergyAcceptance) {
				// Mechanism C: compare both layouts in the same container.  The current layout is
				// feasible at `current.s`; evaluating at a slightly larger scale makes its energy
				// positive and turns the acceptance test into the paper's E(Y) - E(X) < ThE.
				// The threshold is dimensionless and multiplied by s_e^2 so that it scales with
				// the squared length unit of the energy (section 7 of the mechanism document).
				const Coord evalScale = (1.0 + pr.energyProbe) * current.s;
				const Coord deltaE = energy::overlapEnergy(candidate.p, a, evalScale)
					- energy::overlapEnergy(current.p, a, evalScale);
				const Coord threshold = energyTheta * evalScale * evalScale;
				const bool betterScale = candidate.s > current.s + pr.acceptTol;
				// `deltaE != 0` mirrors the paper's rule against accepting a no-op move.  A strict
				// improvement in the actual objective is always accepted, because the energy probe
				// is a fixed-container surrogate rather than the packing side length itself.
				const bool acceptedByEnergy = betterScale
					|| (pr.allowWorsening && deltaE < threshold && deltaE != 0.0);
				if (acceptedByEnergy) {
					current = candidate;
					++accepted;
				} else {
					++rejected;
				}
				energyTheta = accepted > pr.acceptRejectRatio * rejected
					? energyTheta * pr.energyThetaFactor
					: energyTheta / pr.energyThetaFactor;
				energyTheta = common::max2(pr.energyThetaMin,
					common::min2(energyTheta, pr.energyThetaMax));
			} else {
				const Coord delta = current.s / candidate.s - 1.0;
				const bool boundedWorsening = pr.allowWorsening && delta > pr.acceptTol && delta <= theta
					&& best.s / candidate.s <= 1.0 + pr.thetaMax;
				if (delta < -pr.acceptTol || boundedWorsening) {
					current = candidate;
					++accepted;
				} else {
					++rejected;
				}
				theta = accepted > pr.acceptRejectRatio * rejected
					? theta * pr.thetaFactor
					: theta / pr.thetaFactor;
				theta = common::max2(pr.thetaMin, common::min2(theta, pr.thetaMax));
			}
			if (updateBest(candidate)) {
				failures = 0;
				gapIdle = 0;
				useGap = jumped;
				continue;
			}
		}
		if (jumped) { ++gapIdle; }
		++failures;
		useGap = !useGap;

		// Mechanism C is also given short, stagnation-triggered windows inside the main loop.
		// A burst is capped both by the remaining C budget and by the time before the tail reserve,
		// so it cannot eat into the final fixed-scale search or the deep polish margin.
		if (energyEnabled && pr.energyBurstMs > 0 && pr.energyBurstEveryFailures > 0
			&& failures % pr.energyBurstEveryFailures == 0
			&& burstBudgetLeft > 0 && mainTimeLeft() > 0) {
			const long long beforeRemaining = searchTimeLeft();
			long long allowed = mainTimeLeft();
			if (burstBudgetLeft < allowed) { allowed = burstBudgetLeft; }
			if (pr.energyBurstMs < allowed) { allowed = pr.energyBurstMs; }
			if (allowed > 0) {
				const long long stopAt = beforeRemaining - allowed;
				const TimeLeft sliceTime = [&]() { return searchTimeLeft() - stopAt; };
				const Coord previousBest = best.s;
				fullEnergySearch(a, best, rng, pr, rMax, sliceTime, verify, report);
				burstBudgetLeft -= (beforeRemaining - searchTimeLeft());
				if (best.s > previousBest) {
					current = best;
					failures = accepted = rejected = 0;
					gapIdle = 0;
					useGap = false;
					theta = pr.thetaInitial;
					energyTheta = pr.energyThetaInitial;
					continue;
				}
			}
		}
	}

	// Complete mechanism C: fixed-container energy search with infeasible intermediate layouts.
	if (energyReserve > 0 && searchTimeLeft() > 0) {
		fullEnergySearch(a, best, rng, pr, rMax, searchTimeLeft, verify, report);
	}

	// Deep-polish the best layout: SUMT removes the residual gap, the contact equations fix the
	// centers and `capScale` returns the exact feasible scale (see docs/alg1-exact-polish.md).
	if (restMilliSec() > 0) {
		common::Layout fitted = best;
		polish(fitted, true, restMilliSec);
		if (fitted.s > best.s && verify(fitted, output)) {
			best = fitted;
			report(output, rMax / best.s);
		}
	}
}

} // namespace basin


// ------------------------------ entrance of the unit square model -----------------------------
void solve(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
	const int n = pucs.circleNum;
	if (n <= 0 || pucs.radii.size() < static_cast<size_t>(n)) { return; }

	Coord rMax = 0.0;
	for (int i = 0; i < n; ++i) {
		if (!(pucs.radii[i] > 0.0) || !std::isfinite(pucs.radii[i])) { return; }
		rMax = common::max2(rMax, pucs.radii[i]);
	}
	if (!(rMax > 0.0)) { return; }

	if (n == 1) { // the optimum is exact and trivial.
		CenterCoords output(1);
		output[0][0] = 0.0;
		output[0][1] = 0.0;
		const Coord side = 2.0 * pucs.radii[0];
		if (std::isfinite(side)) { reportNewOptima(output, side); }
		return;
	}

	std::vector<Coord> a(n);
	for (int i = 0; i < n; ++i) {
		a[i] = pucs.radii[i] / rMax;
	}

	common::Params pr;
	if (!common::isValidContactParams(pr)) { return; }
	common::resolveContactStrategy(n, pr);
	common::Rng rng(seed);

	auto verify = [&](const common::Layout& layout, CenterCoords& output) {
		const Coord side = rMax / layout.s;
		if (!(layout.s > 0.0) || !std::isfinite(side)) { return false; }
		const Coord half = 0.5 * side;
		output.resize(n);
		for (int i = 0; i < n; ++i) {
			for (int axis = 0; axis < 2; ++axis) {
				output[i][axis] = side * (layout.p[i][axis] - 0.5);
				if (!(std::fabs(output[i][axis]) <= half - pucs.radii[i])) { return false; }
			}
			for (int j = 0; j < i; ++j) {
				const Coord dx = output[i][0] - output[j][0];
				const Coord dy = output[i][1] - output[j][1];
				if (!(std::hypot(dx, dy) >= pucs.radii[i] + pucs.radii[j])) { return false; }
			}
		}
		return true;
	};
	basin::hop(a, rng, pr, rMax, restMilliSec, verify, reportNewOptima);
}

} // namespace jtz


#ifdef SZX_LOCAL_DEBUG
// write a layout as an HTML/SVG file for local visual inspection.
void draw(const PackUnequalCircleInSquare& input, const CenterCoords& output, const std::string& filePath = "peccp.visualization.html") {
	Coord r = 0;
	goal::SvgDrawer<Coord> sd;
	for (CircleId c = 0; c < input.circleNum; ++c) {
		const Len d = (std::max)(std::abs(output[c][0]), std::abs(output[c][1])) + input.radii[c];
		if (d > r) { r = d; }
		sd.circle(output[c][0], output[c][1], input.radii[c], std::to_string(c));
	}
	sd.rect(-r, -r, 2 * r, 2 * r);
	std::ofstream ofs(filePath);
	ofs << sd.toStr(-r - 1, -r - 1, 2 * r + 2, 2 * r + 2, "1080px", "1080px",
		"<style>circle, rect { stroke:black; stroke-width: 1px; fill:transparent; vector-effect: non-scaling-stroke; } text { vector-effect: non-scaling-stroke; }</style>") << std::endl;
}
#endif // SZX_LOCAL_DEBUG


// solver entrance.
void solvePackUnequalCircleInSquare(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
#ifdef SZX_LOCAL_DEBUG
	// remember the best layout so that the visualization is written once when the search ends.
	CenterCoords bestOutput;
	Len bestSquareLen = 0.0;
	bool hasOutput = false;
	jtz::solve(pucs, [&](const CenterCoords& output, Len objVal) {
		bestOutput = output;
		bestSquareLen = objVal;
		hasOutput = true;
		return reportNewOptima(output, objVal);
	}, restMilliSec, seed);
	if (hasOutput) {
		// keep every run instead of overwriting one fixed file.
		Coord radiusSum = 0.0;
		for (CircleId c = 0; c < pucs.circleNum; ++c) { radiusSum += pucs.radii[c]; }
		const std::string path = std::string("peccp_n") + std::to_string(pucs.circleNum)
			+ "_r" + std::to_string(static_cast<long long>(radiusSum * 1000000.0))
			+ "_seed" + std::to_string(seed) + ".html";
		draw(pucs, bestOutput, path);
	}
#else
	jtz::solve(pucs, reportNewOptima, restMilliSec, seed);
#endif // SZX_LOCAL_DEBUG
}

}
