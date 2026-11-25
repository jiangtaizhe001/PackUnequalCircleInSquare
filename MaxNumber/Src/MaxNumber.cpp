////////////////////////////////
/// usage : 1.	implementation for max number solver.
/// 
/// note  : 1.	this file can be modified.
////////////////////////////////

#include "MaxNumber.h"

#include <random>


using namespace std;


namespace szx {

// solver entrance.
void solveMaxNumber(const MaxNumber& mn, ReportNewOptima reportNewOptima, TimeLeft restMilliSec, int seed) {
	// init random number generator (it is recommended to avoid using `rand()` in `stdlib.h`).
	// `rand() % n` produces biased random number (numbers less than $2^32 mod n$ may be selected with slightly higher probability).
	mt19937 rand(seed);
	// random number in uniform distribution.
	auto randBetween = [&](int lb, int ub) { return uniform_int_distribution<int>(lb, ub - 1)(rand); };
	(void)randBetween;

	// 该问题是 P 问题, 直接线性扫描即可精确求解:
	// 1) 先找出不超过 `upperBound + tolerance` 的最大值 (带容差比较, 相等不具传递性);
	// 2) 再收集所有与该最大值在容差内相等的候选数。
	Nums output;
	if (mn.count <= 0) { return; }

	RealNum maxNum = 0;
	bool found = false;
	for (int i = 0; i < mn.count; ++i) {
		if (restMilliSec() <= 0) { return; } // 必须保持超时检查
		RealNum n = mn.nums[i];
		if (n > mn.upperBound + mn.tolerance) { continue; } // 超过上界的数不可用
		if ((!found) || (n > maxNum + mn.tolerance)) {
			maxNum = n;
			found = true;
		}
	}
	if (!found) { return; }

	for (int i = 0; i < mn.count; ++i) {
		RealNum n = mn.nums[i];
		if (n > mn.upperBound + mn.tolerance) { continue; }
		if (n >= maxNum - mn.tolerance) { output.push_back(n); }
	}

	reportNewOptima(output, maxNum);
}

}
