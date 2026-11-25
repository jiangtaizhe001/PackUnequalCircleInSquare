////////////////////////////////
/// usage : 1.	implementation for packing unequal circle in square solver.
/// 
/// note  : 1.	this file can be modified.
////////////////////////////////

#include "PackUnequalCircleInSquare.h"

#include <cmath>
#include <functional>
#include <random>
#include <vector>


using namespace std;


namespace szx {


// =============================================================================================
// Randomized perturbation + event driven billiard compaction inside a monotonic basin hopping
// framework (see `docs/alg1.md`).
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
	Coord geomTol;             // tolerance of the full geometry check.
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
	int zeroEventLimit;        // consecutive zero time events that terminate a segment.
	long long compactBudgetMs; // hard cap of the wall clock budget of one compaction.
	long long timeMarginMs;    // reserved part of the global time limit.
	Coord acceptTol;           // relative scale improvement needed to accept a candidate.
	Coord boundTol;            // relative gap to the scale upper bound that stops the search.

	Params()
		: eta(1e-9), geomTol(1e-12), shrinkBase(0.02), shrinkMax(0.08), shrinkStep(0.02),
		alphaBase(0.2), alphaMax(0.6), alphaFailStep(0.02), globalAlphaScale(0.6),
		globalPerturbProb(0.5), perturbAttempts(8), kappa(0.05), mixDuration(2.0), segDuration(8.0),
		eventPerCircle(40), maxGrowthSegments(24), stallLimit(3), restartLimit(30),
		zeroEventLimit(64), compactBudgetMs(20000), timeMarginMs(30), acceptTol(1e-6), boundTol(1e-9) {}
};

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

// minimum gap over all circle-circle and circle-wall constraints.
Coord minGap(const common::Positions& p, const std::vector<Coord>& a, Coord s) {
	const int n = static_cast<int>(a.size());
	Coord gap = common::Inf;
	for (int i = 0; i < n; ++i) {
		const Coord r = a[i] * s;
		gap = common::min2(gap, p[i][0] - r);
		gap = common::min2(gap, 1.0 - p[i][0] - r);
		gap = common::min2(gap, p[i][1] - r);
		gap = common::min2(gap, 1.0 - p[i][1] - r);
		for (int j = 0; j < i; ++j) {
			const Coord dx = p[i][0] - p[j][0];
			const Coord dy = p[i][1] - p[j][1];
			gap = common::min2(gap, std::sqrt(dx * dx + dy * dy) - (a[i] + a[j]) * s);
		}
	}
	return gap;
}

bool isFeasible(const common::Positions& p, const std::vector<Coord>& a, Coord s, Coord tol) {
	return (minGap(p, a, s) >= -tol);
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

// tightest feasible scale of a given center layout (used to keep the best feasible snapshot).
common::Layout tighten(const common::Layout& l, const std::vector<Coord>& a, Coord eta) {
	common::Layout r = l;
	const Coord cap = capScale(l.p, a);
	if (cap > 0.0) { r.s = (1.0 - eta) * cap; }
	return r;
}

} // namespace geom


// ------------------------------ collision : event driven billiards ---------------------------
namespace collision {

const Coord TimeEps = 1e-12;        // tolerance of a non negative event time.
const Coord RateEps = 1e-12;        // closing rate threshold of a contact.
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
	int status;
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

// earliest event of the current instant, together with the minimum gap of all constraints.
bool scanEvent(const Sim& sim, const std::vector<Coord>& a, Coord g, Event& ev, Coord& minGap) {
	const int n = static_cast<int>(a.size());
	ev.type = NoEvent;
	ev.t = common::Inf;
	minGap = common::Inf;
	for (int i = 0; i < n; ++i) {
		for (int w = 0; w < 4; ++w) {
			const Coord h = wallDistance(sim.p, i, w) - a[i] * sim.s;
			if (h < minGap) { minGap = h; }
			const Coord t = wallContactTime(sim, a, g, i, w);
			if (t < ev.t) { ev.t = t; ev.type = CircleWall; ev.i = i; ev.j = w; }
		}
		for (int j = 0; j < i; ++j) {
			const Coord dx = sim.p[i][0] - sim.p[j][0];
			const Coord dy = sim.p[i][1] - sim.p[j][1];
			const Coord gap = std::sqrt(dx * dx + dy * dy) - (a[i] + a[j]) * sim.s;
			if (gap < minGap) { minGap = gap; }
			const Coord t = pairContactTime(sim, a, g, i, j);
			if (t < ev.t) { ev.t = t; ev.type = CirclePair; ev.i = i; ev.j = j; }
		}
	}
	return (ev.type != NoEvent);
}

// resolve all still closing contacts of the current instant (Gauss-Seidel sweeps);
// returns 0 when the batch is settled and 1 when the iteration limit is exceeded.
int resolveBatch(Sim& sim, const std::vector<Coord>& a, Coord g, Coord& minGap, int maxIter) {
	const int n = static_cast<int>(a.size());
	minGap = common::Inf;
	for (int iter = 0; iter < maxIter; ++iter) {
		bool changed = false;
		for (int i = 0; i < n; ++i) {
			for (int j = 0; j < i; ++j) {
				Coord dx = sim.p[i][0] - sim.p[j][0];
				Coord dy = sim.p[i][1] - sim.p[j][1];
				const Coord dist = std::sqrt(dx * dx + dy * dy);
				const Coord ab = a[i] + a[j];
				const Coord gap = dist - ab * sim.s;
				if ((iter == 0) && (gap < minGap)) { minGap = gap; }
				if (gap > TouchEps) { continue; }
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
				if ((iter == 0) && (h < minGap)) { minGap = h; }
				if (h > TouchEps) { continue; }
				const Coord u = nx * sim.v[i][0] + ny * sim.v[i][1] - a[i] * g;
				if (u >= -RateEps) { continue; }
				sim.v[i][0] -= 2.0 * u * nx;
				sim.v[i][1] -= 2.0 * u * ny;
				changed = true;
			}
		}
		if (!changed) { return 0; }
	}
	return 1;
}

// one simulated segment: free flight with scale growth `g` interrupted by elastic contacts.
SegmentResult billiards(const common::Layout& start, const std::vector<Coord>& a, Coord g,
	Coord duration, int maxEvents, common::Rng& rng, const common::Params& pr, Coord sMax,
	const TimeLeft& restMilliSec)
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

	res.safe.s = common::min2(sim.s, (1.0 - pr.eta) * geom::capScale(sim.p, a));

	Event ev;
	Coord minGap = common::Inf;
	scanEvent(sim, a, g, ev, minGap);

	const int maxBatchIter = (4 * n > 64) ? (4 * n) : 64;
	Coord t = 0.0;
	int zeroRun = 0;

	while (t < duration) {
		if (!(restMilliSec() > 0)) { break; } // the required time out check.
		if ((g > 0.0) && (sim.s >= sMax)) { break; }

		Coord dt = duration - t;
		if (g > 0.0) {
			const Coord growTime = (sMax - sim.s) / g;
			if (growTime < dt) { dt = growTime; }
		}
		bool atEvent = false;
		if ((ev.type != NoEvent) && (ev.t <= dt)) {
			dt = common::max2(ev.t, 0.0);
			atEvent = true;
		}
		if (dt < 0.0) { dt = 0.0; }

		if (dt > 0.0) {
			for (int i = 0; i < n; ++i) {
				sim.p[i][0] += sim.v[i][0] * dt;
				sim.p[i][1] += sim.v[i][1] * dt;
			}
			sim.s += g * dt;
			t += dt;
			zeroRun = 0;
		} else if (++zeroRun > pr.zeroEventLimit) {
			break; // give up on a stuck sequence of zero time events.
		}

		scanEvent(sim, a, g, ev, minGap);
		if (minGap < -PenetrationTol) { res.status = SegmentFailed; return res; }

		if (atEvent) {
			if (resolveBatch(sim, a, g, minGap, maxBatchIter) != 0) {
				res.status = SegmentBlocked;
				return res;
			}
			++res.events;
			scanEvent(sim, a, g, ev, minGap);
			if (minGap < -PenetrationTol) { res.status = SegmentFailed; return res; }
			if (res.events >= maxEvents) { break; }
		}

		const Coord cap = geom::capScale(sim.p, a);
		if (!(cap > 0.0)) { res.status = SegmentFailed; return res; }
		res.safe.p = sim.p;
		res.safe.s = common::min2(sim.s, (1.0 - pr.eta) * cap);

		if ((g > 0.0) && (sim.s >= sMax)) { break; }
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

// shrink the common scale and perturb the centers, keeping the result feasible.
common::Layout shrinkAndPerturb(const common::Layout& cur, const std::vector<Coord>& a,
	common::Rng& rng, int failures, const common::Params& pr)
{
	const int n = static_cast<int>(a.size());
	Coord shrink = pr.shrinkBase + pr.shrinkStep * failures;
	if (shrink > pr.shrinkMax) { shrink = pr.shrinkMax; }
	const Coord s0 = (1.0 - shrink) * cur.s;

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

	for (int attempt = 0; attempt < pr.perturbAttempts; ++attempt) {
		common::Layout cand = perturbLayout(cur, a, rng, amp, sel);
		if (s0 <= (1.0 - pr.eta) * geom::capScale(cand.p, a)) {
			cand.s = s0;
			return cand;
		}
		amp *= 0.5;
	}
	return common::Layout(cur.p, s0); // fallback: shrink only.
}

// mixing segment plus a few growth segments; returns the best feasible layout it has visited.
common::Layout compact(const common::Layout& start, const std::vector<Coord>& a,
	common::Rng& rng, const common::Params& pr, Coord sMax, const TimeLeft& restMilliSec, long long budgetMs)
{
	const int eventBudget = pr.eventPerCircle * static_cast<int>(a.size());
	common::Layout state = geom::tighten(start, a, pr.eta);
	common::Layout localBest = state;

	collision::SegmentResult seg = collision::billiards(state, a, 0.0, pr.mixDuration, eventBudget, rng, pr, sMax, restMilliSec);
	state = geom::tighten(seg.safe, a, pr.eta);
	if (state.s > localBest.s) { localBest = state; }

	const long long beginMs = restMilliSec(); // the given remaining time callback is the only clock used.
	Coord g = pr.kappa * state.s;
	int stalls = 0;
	for (int k = 0; k < pr.maxGrowthSegments; ++k) {
		if (!(restMilliSec() > 0)) { break; }
		if ((beginMs - restMilliSec()) >= budgetMs) { break; }
		seg = collision::billiards(state, a, g, pr.segDuration, eventBudget, rng, pr, sMax, restMilliSec);
		state = geom::tighten(seg.safe, a, pr.eta);
		if (state.s > localBest.s * (1.0 + 1e-12)) {
			localBest = state;
			stalls = 0;
		} else {
			++stalls;
		}
		if ((seg.status == collision::SegmentFinished) && (state.s < sMax * (1.0 - 1e-12))) {
			g = pr.kappa * state.s; // the segment was cut by its own budget, keep the same relative rate.
		} else {
			g *= 0.5; // blocked or saturated: continue from the safe snapshot with a slower compaction.
		}
		if (stalls >= pr.stallLimit) { break; }
	}
	return localBest;
}

// monotonic basin hopping over the compacted layouts.
common::Layout hop(const std::vector<Coord>& a, common::Rng& rng, const common::Params& pr,
	const TimeLeft& restMilliSec, const std::function<void(const common::Layout&)>& onImprove)
{
	const Coord sMax = geom::scaleUpperBound(a);

	long long budgetMs = restMilliSec() / 8;
	if (budgetMs < 500) { budgetMs = 500; }
	if (budgetMs > pr.compactBudgetMs) { budgetMs = pr.compactBudgetMs; }

	const common::Layout base = geom::tighten(geom::rowLayout(a, rng, false), a, pr.eta);
	common::Layout current = compact(base, a, rng, pr, sMax, restMilliSec, budgetMs);
	common::Layout best = (current.s > base.s) ? current : base;
	onImprove(best);

	int failures = 0;
	while (restMilliSec() > pr.timeMarginMs) {
		if (best.s >= sMax * (1.0 - pr.boundTol)) { break; } // the provable upper bound is reached.

		budgetMs = restMilliSec() / 8;
		if (budgetMs < 500) { budgetMs = 500; }
		if (budgetMs > pr.compactBudgetMs) { budgetMs = pr.compactBudgetMs; }

		if (failures >= pr.restartLimit) { // long stagnation: restart from a new row layout.
			const common::Layout start = shrinkAndPerturb(geom::rowLayout(a, rng, true), a, rng, 0, pr);
			current = compact(start, a, rng, pr, sMax, restMilliSec, budgetMs);
			if (current.s > best.s) { best = current; onImprove(best); }
			failures = 0;
			continue;
		}

		const common::Layout start = shrinkAndPerturb(current, a, rng, failures, pr);
		const common::Layout cand = compact(start, a, rng, pr, sMax, restMilliSec, budgetMs);
		if (geom::isFeasible(cand.p, a, cand.s, pr.geomTol)) {
			if (cand.s > best.s) { best = cand; onImprove(best); }
			if (cand.s > current.s * (1.0 + pr.acceptTol)) {
				current = cand;
				failures = 0;
				continue;
			}
		}
		++failures;
	}
	return best;
}

} // namespace basin


// ------------------------------ entrance of the unit square model -----------------------------
void solve(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
	const int n = pucs.circleNum;
	if (n <= 0) { return; }

	Coord rMax = 0.0;
	for (int i = 0; i < n; ++i) {
		rMax = common::max2(rMax, pucs.radii[i]);
	}
	if (!(rMax > 0.0)) { return; }

	if (n == 1) { // the optimum is exact and trivial.
		CenterCoords output(1);
		output[0][0] = 0.0;
		output[0][1] = 0.0;
		reportNewOptima(output, 2.0 * pucs.radii[0]);
		return;
	}

	std::vector<Coord> a(n);
	for (int i = 0; i < n; ++i) {
		a[i] = pucs.radii[i] / rMax;
	}

	common::Params pr;
	common::Rng rng(seed);

	common::Layout reported;
	bool hasReported = false;
	const std::function<void(const common::Layout&)> onImprove = [&](const common::Layout& l) {
		if (!(l.s > 0.0)) { return; }
		if (hasReported && (l.s <= reported.s * (1.0 + 1e-12))) { return; }
		reported = l;
		hasReported = true;
		const Coord squareLen = rMax / l.s;
		CenterCoords output(n);
		for (int i = 0; i < n; ++i) {
			output[i][0] = squareLen * (l.p[i][0] - 0.5);
			output[i][1] = squareLen * (l.p[i][1] - 0.5);
		}
		reportNewOptima(output, squareLen);
	};

	basin::hop(a, rng, pr, restMilliSec, onImprove);
}

} // namespace jtz


// solver entrance.
void solvePackUnequalCircleInSquare(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
	jtz::solve(pucs, reportNewOptima, restMilliSec, seed);
}

}
