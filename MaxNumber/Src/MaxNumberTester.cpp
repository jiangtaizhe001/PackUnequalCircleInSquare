////////////////////////////////
/// usage : 1.	implementation for max number tester and checker.
/// 
/// note  : 1.	this file is a template file.
///			2.	this file will be replaced by standard implementation after submission.
////////////////////////////////

#include "MaxNumber.h"
#include "Util.h"

#include <iostream>
#include <fstream>
#include <sstream>

#include <thread>
#include <atomic>
#include <mutex>

#include <algorithm>
#include <map>
#include <random>


using namespace std;
using namespace std::chrono;


namespace szx {

static constexpr char DataFileDir[] = "Data/";
static constexpr char BaselineFilePath[] = "Data/0.Baseline.txt";
static constexpr char OutputFileExt[] = ".log";
static constexpr char LogFileDir[] = "Submission/";
static constexpr char LogFileName[] = "/run.log";
static constexpr long long ByteMemoryLimit = (1ll << 36); // allow using at most 64 GB RAM.
static constexpr long long ExitExtraWaitSeconds = 8;
static constexpr int EstInstanceNum = 64;
static constexpr int RandSeedInit = 4082;
enum ExitCode { Ok = 0, TimeLimitExceeded = -1, OutOfMemory = -2 };


void loadInput(istream& is, MaxNumber& mn) {
	is >> mn.count >> mn.upperBound >> mn.tolerance;
	for (RealNum n; is >> n; mn.nums.push_back(n)) {}
}

void saveOutput(ostream& os, const Nums& nums) {
	for (auto n = nums.begin(); n != nums.end(); ++n) { os << *n << '\t'; }
}


// best known solution recorder and reference checker implementation.
class MaxNumberTester {
public:
	struct Status {
		// objective value.
		RealNum maxNum; // the value of found max number.
		// constraint violations.
		RealNum exceedBound;
		int countMismatch; // the mismatch between the count of reported and actual max numbers.

		bool isFeasible() const { return (exceedBound == 0) && (countMismatch == 0); }
	};


	MaxNumberTester(const MaxNumber& input)
		: mn(input), bestObjVal(0), reportTime(std::chrono::steady_clock::now()) {}


	// call this method each time you find a better solution.
	// return true if the best known solution is updated.
	bool reportNewOptima(const Nums& output, RealNum objVal) {
		if (objVal <= bestObjVal) { return false; }
		reportTime = steady_clock::now();
		bestObjVal = objVal;
		bestSln = output;
		return true;
	}

	// check if constraints are satisfied and calculate the objective value.
	Status check() const { return check(bestSln); }
	Status check(const Nums& output) const {
		Status s = { 0 };

		for (auto n = mn.nums.begin(); n != mn.nums.end(); ++n) {
			if (*n > mn.upperBound + mn.tolerance) { continue; }
			if (s.maxNum < *n) { s.maxNum = *n; }
		}

		s.countMismatch = static_cast<int>(output.size());
		for (auto n = mn.nums.begin(); n != mn.nums.end(); ++n) {
			if (*n > mn.upperBound + mn.tolerance) { continue; }
			if (*n >= s.maxNum - mn.tolerance) { --s.countMismatch; }
		}
		if (s.countMismatch != 0) { return s; }

		RealNum maxNum = 0;
		for (auto n = output.begin(); n != output.end(); ++n) {
			if (maxNum < *n) { maxNum = *n; }
		}
		if (maxNum > mn.upperBound + mn.tolerance) {
			s.exceedBound = maxNum - mn.upperBound;
		}

		return s;
	}

	const Nums& getBestSln() const { return bestSln; }
	TimePoint getReportTime() const { return reportTime; }

protected:
	const MaxNumber& mn;

	RealNum bestObjVal;
	Nums bestSln;
	TimePoint reportTime;
};


LONG WINAPI UnhandledExceptionFilter(EXCEPTION_POINTERS*) {
	ExitProcess(1);
	return EXCEPTION_EXECUTE_HANDLER;
}
void init() {
	MemoryUsage::byteMemoryLimit(ByteMemoryLimit);

	SetUnhandledExceptionFilter(UnhandledExceptionFilter);
	SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
}

MaxNumberTester::Status test(const MaxNumber& input, long long secTimeout, int randSeed,
	const std::string& exeName, const std::string& instanceName, RealNum bestMaxNum) {
	MaxNumberTester tester(input);

	volatile bool* running = new bool(true);
	thread watchDog([running, secTimeout]() { // terminate the process if time limit exceeded.
		this_thread::sleep_for(seconds(secTimeout + ExitExtraWaitSeconds));
		if (*running) { exit(TimeLimitExceeded); }
		delete running;
	});
	watchDog.detach();

	TimePoint begTime = steady_clock::now();
	TimePoint endTime = begTime + seconds(secTimeout);
	solveMaxNumber(input,
		[&](const Nums& output, RealNum objVal) { return tester.reportNewOptima(output, objVal); },
		[&]() { return Timer::msDuration(steady_clock::now(), endTime); }, randSeed);
	*running = false;

	MaxNumberTester::Status status = tester.check();

	if ((status.maxNum > bestMaxNum) && status.isFeasible()) {
		string slnPath(DataFileDir + instanceName + '[' + to_string(status.maxNum) + ']' + exeName + OutputFileExt);
		ofstream slnFile(slnPath);
		saveOutput(slnFile, tester.getBestSln());
	}

	string logPath(LogFileDir + exeName + LogFileName);
	static mutex logFileMutex;
	lock_guard<mutex> logFileGuard(logFileMutex);
	ofstream log(logPath, ios::app);
	log << instanceName << '\t' << randSeed << '\t' << status.maxNum << '\t'
		<< Timer::msDuration(begTime, tester.getReportTime()) << '\t'
		<< status.exceedBound << '\t' << status.countMismatch << endl;

	return status;
}

void testOne(istream& inputStream, long long secTimeout, int randSeed,
	const string& exeName, const string& instanceName, RealNum bestMaxNum) {
	init();
	MaxNumber mn;
	loadInput(inputStream, mn);
	test(mn, secTimeout, randSeed, exeName, instanceName, bestMaxNum);
}

void testAll(const string& exeName) {
	init();

	struct Test {
		int level;
		string name;
		int repeat;
		int minOptRun; // if the number of runs that finds the optima is less than total `minOptRun` of this level, the following levels will be skipped.
		long long secTimeout;
		RealNum bestMaxNum;
	};

	// load instance list.
	vector<Test> tests; tests.reserve(EstInstanceNum);
	istringstream baselineStream(File::readAllByte(BaselineFilePath));
	for (Test t; baselineStream >> t.level >> t.name >> t.repeat >> t.minOptRun >> t.secTimeout >> t.bestMaxNum; tests.push_back(t)) {}
	stable_sort(tests.begin(), tests.end(), [](const Test& l, const Test& r) { return l.level < r.level; });

	map<int, int> totalRunNums;
	map<int, int> totalOptRunNums;
	for (size_t i = 0; i < tests.size(); ++i) {
		totalRunNums[tests[i].level] += tests[i].repeat;
		totalOptRunNums[tests[i].level] += tests[i].minOptRun;
		tests[i].level = static_cast<int>(totalRunNums.size()) - 1;
	}
	vector<atomic<int>> runNums(totalRunNums.size());
	vector<atomic<int>> optRunNums(totalRunNums.size());
	auto trn = totalRunNums.begin();
	auto torn = totalOptRunNums.begin();
	for (size_t l = 0; trn != totalRunNums.end(); ++l, ++trn, ++torn) {
		runNums[l] = trn->second;
		optRunNums[l] = torn->second;
	}

	// load instances.
	int workerNum = thread::hardware_concurrency() / 2;
	vector<MaxNumber> inputs(tests.size());
	JobFighter::fightForJob(workerNum, [&](JobFighter::IsJobTaken isJobTaken) {
		for (size_t i = 0; i < tests.size(); ++i) {
			if (isJobTaken()) { continue; }
			istringstream inputStream(File::readAllByte(DataFileDir + tests[i].name));
			loadInput(inputStream, inputs[i]);
		}
	}, 0);

	// launch solver.
	volatile bool tooManyNonOptRuns = false;
	JobFighter::fightForJob(workerNum, [&](JobFighter::IsJobTaken isJobTaken) {
		mt19937 rgen(RandSeedInit);
		for (size_t i = 0; i < tests.size(); ++i) {
			for (int k = 0; k < tests[i].repeat; ++k) {
				if (tooManyNonOptRuns) { return; }
				if (isJobTaken()) { rgen(); continue; }

				MaxNumberTester::Status status = test(inputs[i], tests[i].secTimeout, rgen(), exeName, tests[i].name, tests[i].bestMaxNum);

				if ((status.maxNum >= tests[i].bestMaxNum) && status.isFeasible()) { --optRunNums[tests[i].level]; }
				if (--runNums[tests[i].level] <= 0) {
					if (optRunNums[tests[i].level] > 0) {
						tooManyNonOptRuns = true;
						return;
					}
				}
			}
		}
	});
}

}
