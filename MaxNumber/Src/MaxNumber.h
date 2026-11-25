////////////////////////////////
/// usage : 1.	interface for max number solver.
/// 
/// note  : 1.	this file is a template file.
///			2.	this file will be replaced by standard implementation after submission.
////////////////////////////////

#ifndef CN_HUST_SZX_NPBENCHMARK_MAX_NUMBER_H
#define CN_HUST_SZX_NPBENCHMARK_MAX_NUMBER_H


#include <chrono>
#include <functional>
#include <string>
#include <vector>


namespace szx {

using RealNum = double;

using TimePoint = std::chrono::steady_clock::time_point;
// return a integer for the time left for the solver in millisecond.
using TimeLeft = std::function<long long()>;

// input data.
struct MaxNumber {
	int count; // number of candidate numbers.
	RealNum upperBound; // if we return `x` as the max number, it must satisfy `x <= upperBound`.
	RealNum tolerance; // if `abs(a - b) < tolerance`, we will treat `a == b`.
	std::vector<RealNum> nums; // candidate numbers.
};

// output data.
using Nums = std::vector<RealNum>; // `Nums[n]` is the `n`th max number.

// return true if the `output` updates the optima according to `objValue`.
using ReportNewOptima = std::function<bool(const Nums& output, RealNum objVal)>;


// solver interface.
void solveMaxNumber(const MaxNumber& input,
	ReportNewOptima reportNewOptima,
	TimeLeft restMilliSec,
	int seed);

}


#endif // CN_HUST_SZX_NPBENCHMARK_MAX_NUMBER_H
