////////////////////////////////
/// usage : 1.	interface for packing unequal circle in square solver.
/// 
/// note  : 1.	this file is a template file.
///			2.	this file will be replaced by standard implementation after submission.
////////////////////////////////

#ifndef CN_HUST_SZX_NPBENCHMARK_SZX_PACK_UNEQUAL_CIRCLE_IN_SQUARE_H
#define CN_HUST_SZX_NPBENCHMARK_SZX_PACK_UNEQUAL_CIRCLE_IN_SQUARE_H


#include <array>
#include <chrono>
#include <functional>
#include <string>
#include <vector>


namespace szx {

using CircleId = int; // ID that counts from 0, i.e., 0, 1, 2, 3, ...
using Coord = double;
using Coord2d = std::array<Coord, 2>; // position in 2D plane.
using Len = Coord;

using TimePoint = std::chrono::steady_clock::time_point;
// return a integer for the time left for the solver in millisecond.
using TimeLeft = std::function<long long()>;


// input data.
struct PackUnequalCircleInSquare {
	CircleId circleNum;
	Len tolerance; // length tolerance for circle overlapping.
	Len refSquareLen; // reference square edge length, may not be the optimal value.
	std::vector<Len> radii; // `radii[c]` gives the radius of circle `c`.
};

// output data.
using CenterCoords = std::vector<Coord2d>; // `CenterCoords[c]` is the 2D position of center of circle `c`.

// return true if the `output` updates the optima according to `objValue`.
using ReportNewOptima = std::function<bool(const CenterCoords& output, Len objVal)>;


// solver interface.
void solvePackUnequalCircleInSquare(const PackUnequalCircleInSquare& input,
	ReportNewOptima reportNewOptima,
	TimeLeft restMilliSec,
	int seed);

}


#endif // CN_HUST_SZX_NPBENCHMARK_SZX_PACK_UNEQUAL_CIRCLE_IN_SQUARE_H
