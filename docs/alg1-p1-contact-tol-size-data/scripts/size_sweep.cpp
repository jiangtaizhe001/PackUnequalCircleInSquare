// Stage-0 replay and logic checks for the P1 size/relative-cap experiment.
// Compile from repository root:
//   g++ -std=c++17 -O2 -pipe -I PackUnequalCircleInSquare/Src \
//     Results/p1-contact-tol-size/scripts/size_sweep.cpp -o Results/p1-contact-tol-size/scripts/size_sweep.exe
#include "../../../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace szx;
using namespace szx::jtz;

struct Snap {
	common::Layout lay;
	std::vector<Coord> a;
	Coord sGeo;
};

static std::vector<Snap> loadSnaps(const std::string& path) {
	std::ifstream in(path);
	std::vector<Snap> snaps;
	if (!in) { return snaps; }
	std::string line;
	Snap cur;
	int state = 0;
	int n = 0;
	while (std::getline(in, line)) {
		if (line.empty()) { continue; }
		std::istringstream ss(line);
		std::string tag;
		ss >> tag;
		if (tag == "S") {
			if (state == 3) { snaps.push_back(cur); }
			cur = Snap();
			ss >> n >> cur.lay.s >> cur.sGeo;
			cur.lay.p.resize(n);
			cur.a.resize(n);
			state = 1;
		} else if (tag == "A") {
			for (int i = 0; i < n; ++i) { ss >> cur.a[i]; }
			state = 2;
		} else if (tag == "P") {
			for (int i = 0; i < n; ++i) { ss >> cur.lay.p[i][0] >> cur.lay.p[i][1]; }
			state = 3;
		}
	}
	if (state == 3) { snaps.push_back(cur); }
	return snaps;
}

struct Cfg {
	std::string name;
	common::Params pr;
};

static Coord computeCap(const common::Params& raw, int n, const common::Layout& lay) {
	common::Params pr = raw;
	common::resolveContactStrategy(n, pr);
	const Coord base = pr.contactTol;
	if (!pr.useAdaptiveContactTol || n < pr.contactAdaptiveMinCircles || !(lay.s > 0.0) || !std::isfinite(lay.s)) {
		return base;
	}
	if (pr.contactTolRelMax > 0.0) {
		const Coord rel = pr.contactTolRelMax * lay.s;
		if (std::isfinite(rel)) {
			return common::max2(base, common::min2(common::max2(base, pr.contactTolMax), rel));
		}
	}
	return common::max2(base, pr.contactTolMax);
}

static bool sameVoids(const std::vector<moves::Void>& x, const std::vector<moves::Void>& y) {
	if (x.size() != y.size()) { return false; }
	for (size_t i = 0; i < x.size(); ++i) {
		if (x[i].c[0] != y[i].c[0] || x[i].c[1] != y[i].c[1] || x[i].r != y[i].r) { return false; }
	}
	return true;
}

static int failures = 0;

static void check(bool ok, const std::string& what) {
	if (!ok) {
		++failures;
		std::cerr << "FAIL: " << what << "\n";
	}
}

static void logicChecks() {
	// 1. parameter validation rejects invalid values
	{
		common::Params p;
		check(common::isValidContactParams(p), "default params valid");
		p.contactTol = -1.0; check(!common::isValidContactParams(p), "negative contactTol rejected"); p = common::Params();
		p.contactTolMax = std::numeric_limits<Coord>::infinity(); check(!common::isValidContactParams(p), "inf contactTolMax rejected"); p = common::Params();
		p.contactTolFactor = 1.0; check(!common::isValidContactParams(p), "invalid factor rejected"); p = common::Params();
		p.contactTolMaxTries = -1; check(!common::isValidContactParams(p), "negative tries rejected"); p = common::Params();
		p.contactAdaptiveMinCircles = -1; check(!common::isValidContactParams(p), "negative min circles rejected"); p = common::Params();
		p.contactTolRelMax = -0.5; check(!common::isValidContactParams(p), "negative rel max rejected"); p = common::Params();
		p.contactTolRelMax = std::numeric_limits<Coord>::quiet_NaN(); check(!common::isValidContactParams(p), "nan rel max rejected"); p = common::Params();
		p.contactRelativeSplit = 64; check(!common::isValidContactParams(p), "split without large coefficient rejected"); p = common::Params();
		p.contactRelativeSplit = 64; p.contactTolRelMaxLarge = 0.008; p.contactAdaptiveMinCircles = 64;
		check(!common::isValidContactParams(p), "split <= min circles rejected"); p = common::Params();
		p.contactRelativeSplit = 64; p.contactTolRelMaxLarge = 0.008; p.contactAdaptiveMinCircles = 16;
		check(common::isValidContactParams(p), "valid dual-tier params accepted");
	}

	// 2. tier selection: switch gating and 63/64/65 split boundary
	for (int T : {16, 24, 32, 40, 50, 64}) {
		for (int n : {T - 1, T, T + 1}) {
			common::Params raw;
			raw.contactAdaptiveMinCircles = T;
			raw.contactTolMax = 1e-3;
			common::Params pr = raw;
			common::resolveContactStrategy(n, pr);
			check(pr.useAdaptiveContactTol == (n >= T), "gating at T boundary");
			check(pr.contactRelativeSplit == 0, "split resolved");
		}
	}
	for (int n : {63, 64, 65}) {
		common::Params raw;
		raw.contactAdaptiveMinCircles = 16;
		raw.contactRelativeSplit = 64;
		raw.contactTolRelMax = 0.004;
		raw.contactTolRelMaxLarge = 0.008;
		raw.contactTolMax = 2e-3;
		common::Params pr = raw;
		common::resolveContactStrategy(n, pr);
		check(pr.useAdaptiveContactTol, "dual tier enabled above T");
		const Coord want = (n >= 64) ? 0.008 : 0.004;
		check(std::fabs(pr.contactTolRelMax - want) < 1e-15, "dual tier coefficient at 63/64/65");
		common::Layout lay;
		lay.s = 0.1;
		const Coord cap = computeCap(raw, n, lay);
		const Coord wantCap = common::max2(1e-6, common::min2(2e-3, want * 0.1));
		check(std::fabs(cap - wantCap) < 1e-15, "dual tier cap at 63/64/65");
	}
	// 3. cap formula: k=0 absolute, k>0 relative clipped by protection cap and base floor
	{
		common::Layout lay;
		lay.s = 0.1;
		common::Params p;
		p.contactTolMax = 1e-3;
		check(std::fabs(computeCap(p, 20, lay) - 1e-3) < 1e-15, "absolute cap k=0");
		p.contactTolMax = 2e-3; p.contactTolRelMax = 0.001;
		check(std::fabs(computeCap(p, 20, lay) - 1e-4) < 1e-15, "relative cap k=0.001");
		p.contactTolRelMax = 0.016;
		lay.s = 0.2;
		check(std::fabs(computeCap(p, 20, lay) - 2e-3) < 1e-15, "relative cap clipped at 2e-3");
		lay.s = 0.1;
		lay.s = 1e-4; p.contactTolRelMax = 0.001;
		check(std::fabs(computeCap(p, 20, lay) - 1e-6) < 1e-15, "relative cap floored at base");
		lay.s = 0.0;
		check(std::fabs(computeCap(p, 20, lay) - 1e-6) < 1e-15, "lay.s non-positive falls back to base");
	}
}

int main(int argc, char** argv) {
	if (argc < 3) {
		std::cerr << "usage: size_sweep <out.csv> <snap>...\n";
		return 1;
	}
	logicChecks();
	std::ofstream out(argv[1]);
	out << "snapshot,config,n,lay_s,sGeo,cap,chosenTol,v1,v1_over_n,at_base,at_cap,v1_ok\n";
	std::vector<Cfg> cfgs;
	{
		Cfg f; f.name = "F"; f.pr.useAdaptiveContactTol = false; cfgs.push_back(f);
	}
	{
		Cfg a; a.name = "A"; a.pr.useAdaptiveContactTol = true; a.pr.contactTolMax = 1e-3; cfgs.push_back(a);
	}
	{
		Cfg a2; a2.name = "A2"; a2.pr.useAdaptiveContactTol = true; a2.pr.contactTolMax = 2e-3; cfgs.push_back(a2);
	}
	for (Coord k : {0.001, 0.002, 0.004, 0.008, 0.016}) {
		Cfg r; r.name = "R" + std::to_string(static_cast<int>(k * 1000 + 0.5));
		if (k < 0.01) { r.name = "R" + std::string(k == 0.001 ? "001" : k == 0.002 ? "002" : k == 0.004 ? "004" : "008"); }
		else { r.name = "R016"; }
		r.pr.useAdaptiveContactTol = true;
		r.pr.contactTolMax = 2e-3;
		r.pr.contactTolRelMax = k;
		cfgs.push_back(r);
	}
	auto rest = []() -> long long { return 1000000000LL; };
	long long rows = 0;
	for (int fi = 2; fi < argc; ++fi) {
		std::string path = argv[fi];
		std::string inst = path;
		auto slash = inst.find_last_of("/\\");
		if (slash != std::string::npos) { inst = inst.substr(slash + 1); }
		std::vector<Snap> snaps = loadSnaps(path);
		for (size_t si = 0; si < snaps.size(); ++si) {
			const Snap& sn = snaps[si];
			const int n = static_cast<int>(sn.a.size());
			auto tag = inst + "#" + std::to_string(si);
			for (const Cfg& cfg : cfgs) {
				// Snapshot replay goes through solve-like strategy resolution, then chooseContactTolerance.
				common::Params pr = cfg.pr;
				common::resolveContactStrategy(n, pr);
				moves::ContactTolChoice ch = moves::chooseContactTolerance(sn.lay, sn.a, sn.sGeo, pr, rest);
				const Coord cap = computeCap(cfg.pr, n, sn.lay);
				// independent fixed-path check
				bool v1ok = true;
				if (cfg.name == "F" || !pr.useAdaptiveContactTol) {
					std::vector<moves::Void> direct;
					moves::findVoids(sn.lay, sn.a, sn.sGeo, pr.contactTol, direct, rest);
					v1ok = (std::fabs(ch.tol - pr.contactTol) < 1e-18) && sameVoids(ch.v1, direct);
				}
				check(v1ok, "fixed path matches direct findVoids for " + tag + "/" + cfg.name);
				check(ch.tol >= pr.contactTol - 1e-18, "chosenTol >= base for " + tag + "/" + cfg.name);
				check(ch.tol <= cap + 1e-15, "chosenTol <= cap for " + tag + "/" + cfg.name);
				check(std::isfinite(cap) && cap >= pr.contactTol, "cap finite and >= base for " + tag + "/" + cfg.name);

				// tie-break / ladder simulation against direct findVoids
				if (pr.useAdaptiveContactTol) {
					const Coord target = common::max2(1.0, pr.contactVoidTarget * static_cast<Coord>(n));
					const Coord band = common::max2(0.0, common::min2(1.0, pr.contactVoidBand));
					const Coord low = target * (1.0 - band), high = target * (1.0 + band);
					const Coord factor = (pr.contactTolFactor > 1.0) ? pr.contactTolFactor : 10.0;
					const int maxTries = common::max2(0, pr.contactTolMaxTries);
					Coord tol = pr.contactTol;
					Coord bestTol = tol;
					Coord bestDist = common::Inf;
					for (int attempt = 0; attempt <= maxTries && rest() > 0; ++attempt) {
						std::vector<moves::Void> v1;
						moves::findVoids(sn.lay, sn.a, sn.sGeo, tol, v1, rest);
						const Coord dist = std::fabs(static_cast<Coord>(v1.size()) - target);
						if (dist < bestDist) { bestDist = dist; bestTol = tol; }
						const Coord count = static_cast<Coord>(v1.size());
						if (count >= low && count <= high) { break; }
						if (count > high || tol >= cap) { break; }
						tol = common::min2(cap, tol * factor);
						if (!(tol > bestTol)) { break; }
					}
					check(ch.tol == bestTol, "ladder/tie-break matches simulation for " + tag + "/" + cfg.name);
				}
				// dual-scale invariance: same lay.s, shrunk sGeo must keep the same cap
				{
					common::Params pr2 = pr;
					moves::ContactTolChoice ch2 = moves::chooseContactTolerance(sn.lay, sn.a, sn.sGeo * 0.85, pr2, rest);
					check(ch2.tol <= cap + 1e-15, "dual-scale chosenTol bounded by same cap");
				}
				out << tag << "," << cfg.name << "," << n << "," << std::setprecision(17) << sn.lay.s << ","
				    << sn.sGeo << "," << cap << "," << ch.tol << "," << ch.v1.size() << ","
				    << (n ? static_cast<double>(ch.v1.size()) / n : 0.0) << ","
				    << (std::fabs(ch.tol - pr.contactTol) < 1e-18 ? 1 : 0) << ","
				    << (cap > pr.contactTol && std::fabs(ch.tol - cap) <= 1e-15 * std::max(1.0, cap) ? 1 : 0) << ","
				    << (v1ok ? 1 : 0) << "\n";
				++rows;
			}
		}
	}
	out.flush();
	std::cout << "rows=" << rows << " failures=" << failures << "\n";
	return failures == 0 ? 0 : 2;
}
