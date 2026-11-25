////////////////////////////////
/// usage : 1.	implementation for packing unequal circle in square solver.
/// 
/// note  : 1.	this file can be modified.
////////////////////////////////

#include "PackUnequalCircleInSquare.h"
#include "SvgDrawer.h"

#include <random>

#ifdef SZX_LOCAL_DEBUG // the online judge will not define this macro, so it will not trigger the safety check for file I/O API.
#include <iostream>
#include <fstream>
#endif // SZX_LOCAL_DEBUG



using namespace std;


namespace szx {

void draw(const PackUnequalCircleInSquare& input, const CenterCoords& output, const string& filePath = "peccp.visualization.html");

// solver entrance.
void solvePackUnequalCircleInSquare(const PackUnequalCircleInSquare& pucs, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
	// init random number generator (it is recommended to avoid using `rand()` in `stdlib.h`).
	// `rand() % n` produces biased random number (numbers less than $2^32 mod n$ may be selected with slightly higher probability).
	mt19937 rand(seed);
	// random number in uniform distribution.
	auto randBetween = [&](int lb, int ub) { return uniform_int_distribution<int>(lb, ub - 1)(rand); };


	// ---- TODO: implement your own solver which finds and reports the best solution -------------+
	//            to replace the following trivial solver.                                      // |
	//            sample solver: randomly place circles (may be incorrect).                     // |
	Coord squareLen = 0;                                                                        // |
	CenterCoords output(pucs.circleNum);                                                        // |
	//                        +----[ exit before timeout ]                                      // |
	//                        |                                                                 // |
	for (CircleId c = 0; (restMilliSec() > 0) && (c < pucs.circleNum); ++c) {                   // |
		//               +----[ use the random number generator initialized by the given seed ] // |
		//               |                                                                      // |
		output[c][0] = static_cast<Coord>(rand() % 20) - 10;                                    // |
		output[c][1] = static_cast<Coord>(rand() % 20) - 10;                                    // |
	}                                                                                           // |
	//      +----[ report to tester each time you find a better solution ]                      // |
	//      |                                                                                   // |
	reportNewOptima(output, squareLen);                                                         // |
	// --------------------------------------------------------------------------------------------+
	
	// TODO: the following code in this function is for illustration only and can be deleted.
	draw(pucs, output);
}

void draw(const PackUnequalCircleInSquare& input, const CenterCoords& output, const string& filePath) {
	#ifdef SZX_LOCAL_DEBUG
	Coord r = 0;
	goal::SvgDrawer<Coord> sd;
	for (CircleId c = 0; c < input.circleNum; ++c) {
		Len d = (max)(abs(output[c][0]), abs(output[c][1])) + input.radii[c];
		if (d > r) { r = d; }
		sd.circle(output[c][0], output[c][1], input.radii[c], to_string(c));
	}
	sd.rect(-r, -r, 2 * r, 2 * r);
	ofstream ofs(filePath);
	ofs << sd.toStr(-r - 1, -r - 1, 2 * r + 2, 2 * r + 2, "1080px", "1080px",
		"<style>circle, rect { stroke:black; stroke-width: 1px; fill:transparent; vector-effect: non-scaling-stroke; } text { vector-effect: non-scaling-stroke; }</style>") << endl;
	#endif // SZX_LOCAL_DEBUG
}

}
