////////////////////////////////
/// usage : 1.	implementation for packing unequal circle in square tester and checker.
/// 
/// note  : 1.	this file is a template file.
///			2.	this file will be replaced by standard implementation after submission.
////////////////////////////////

#include "PackUnequalCircleInSquare.h"
#include "Util.h"

#include <iostream>
#include <fstream>
#include <sstream>

#include <thread>
#include <atomic>
#include <mutex>

#if !defined(_WIN32)
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#endif

#include <algorithm>
#include <cmath>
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

static constexpr int OutputDigitNum = 15;
static constexpr double ErrorTolerance = 1E-10;


void loadInput(istream& is, PackUnequalCircleInSquare& pucs) {
	char n;
	char type;
	is >> n >> pucs.circleNum >> type;
	pucs.tolerance = ErrorTolerance;
	pucs.radii.resize(pucs.circleNum);
	if (type == 's') { // 's': square root.
		pucs.refSquareLen = 1.3265184348 * pucs.circleNum + 1.4683590158; // empirical formula for N < 100.
		for (CircleId i = 0; i < pucs.circleNum; ++i) { pucs.radii[i] = sqrt(i + 1); }
	} else { // 'i': inverse square root.
		pucs.refSquareLen = 2.56 * pow(pucs.circleNum, 0.61395250693978) + 0.21; // empirical formula for N < 100.
		for (CircleId i = 0; i < pucs.circleNum; ++i) { pucs.radii[i] = sqrt(pucs.circleNum / (i + 1.0)); }
	}
}

void saveOutput(ostream& os, const CenterCoords& centerCoords) {
	os.precision(OutputDigitNum);
	for (auto c = centerCoords.begin(); c != centerCoords.end(); ++c) { os << (*c)[0] << '\t' << (*c)[1] << endl; }
}

// best known solution recorder and reference checker implementation.
class PackUnequalCircleInSquareTester {
public:
	struct Status {
		// objective value.
		Len sqaureLen; // max distance between the container center to each circle's boundary.
		// constraint violations.
		CircleId circleNumDiff;
		Len overlapLen; // max overlap distance between each pair of circles' boundaries.

		bool isFeasible() const { return (circleNumDiff == 0) && (overlapLen == 0); }
	};


	PackUnequalCircleInSquareTester(const PackUnequalCircleInSquare& input)
		: pucs(input), bestObjVal(input.refSquareLen * 2), reportTime(std::chrono::steady_clock::now()) {}


	// call this method each time you find a better solution.
	// return true if the best known solution is updated.
	bool reportNewOptima(const CenterCoords& output, Len objVal) {
		if (objVal >= bestObjVal) { return false; }
		reportTime = steady_clock::now();
		bestObjVal = objVal;
		bestSln = output;
		return true;
	}

	// check if constraints are satisfied and calculate the objective value.
	Status check() const { return check(bestSln); }
	Status check(const CenterCoords& output) const {
		Status s = { 0 };

		s.circleNumDiff = static_cast<CircleId>(output.size()) - pucs.circleNum;
		if (s.circleNumDiff != 0) { return s; }

		for (CircleId i = 0; i < pucs.circleNum; ++i) {
			Len l = (max)(abs(output[i][0]), abs(output[i][1])) + pucs.radii[i];
			if (s.sqaureLen < l) { s.sqaureLen = l; }
			for (CircleId j = 0; j < i; ++j) { // OPT[szx][5]: line sweep + indexed tree, divide and conquer.
				Len d = pucs.radii[i] + pucs.radii[j] - hypot(output[i][0] - output[j][0], output[i][1] - output[j][1]);
				if (s.overlapLen < d) { s.overlapLen = d; }
			}
		}
		s.sqaureLen *= 2;
		if (s.overlapLen < pucs.tolerance) { s.overlapLen = 0; }

		return s;
	}

	const CenterCoords& getBestSln() const { return bestSln; }
	TimePoint getReportTime() const { return reportTime; }

protected:
	const PackUnequalCircleInSquare& pucs;

	Len bestObjVal;
	CenterCoords bestSln;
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

#if defined(_WIN32)
static bool writeAll(HANDLE handle, const char* bytes, size_t count) {
	while (count > 0) {
		const DWORD chunk = static_cast<DWORD>((count > 0x40000000u) ? 0x40000000u : count);
		DWORD written = 0;
		if (!WriteFile(handle, bytes, chunk, &written, nullptr) || written == 0) { return false; }
		bytes += written;
		count -= written;
	}
	return true;
}

// Several solver processes may share one log when npbench runs with --jobs > 1.  The
// process-local mutex around this call cannot serialize those processes, so take an exclusive
// byte-range lock (released by Windows if the process dies), seek to the end while holding it,
// and emit the complete record before unlocking.
static void appendLogLine(const string& path, const string& line) {
	HANDLE handle = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (handle == INVALID_HANDLE_VALUE) { return; }

	OVERLAPPED lock = {};
	if (LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &lock)) {
		LARGE_INTEGER end = {};
		if (SetFilePointerEx(handle, end, nullptr, FILE_END)) {
			writeAll(handle, line.data(), line.size());
		}
		OVERLAPPED unlock = {};
		UnlockFileEx(handle, 0, MAXDWORD, MAXDWORD, &unlock);
	}
	CloseHandle(handle);
}
#else
static void appendLogLine(const string& path, const string& line) {
	const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0666);
	if (fd < 0) { return; }
	while (::flock(fd, LOCK_EX) != 0) {
		if (errno != EINTR) { ::close(fd); return; }
	}
	size_t offset = 0;
	while (offset < line.size()) {
		const ssize_t written = ::write(fd, line.data() + offset, line.size() - offset);
		if (written > 0) { offset += static_cast<size_t>(written); }
		else if (written < 0 && errno == EINTR) { continue; }
		else { break; }
	}
	::flock(fd, LOCK_UN);
	::close(fd);
}
#endif

PackUnequalCircleInSquareTester::Status test(const PackUnequalCircleInSquare& input, long long secTimeout, int randSeed,
	const std::string& exeName, const std::string& instanceName, Len bestColorNum) {
	PackUnequalCircleInSquareTester tester(input);

	volatile bool* running = new bool(true);
	thread watchDog([running, secTimeout]() { // terminate the process if time limit exceeded.
		this_thread::sleep_for(seconds(secTimeout + ExitExtraWaitSeconds));
		if (*running) { exit(TimeLimitExceeded); }
		delete running;
	});
	watchDog.detach();

	TimePoint begTime = steady_clock::now();
	TimePoint endTime = begTime + seconds(secTimeout);
	solvePackUnequalCircleInSquare(input,
		[&](const CenterCoords& output, Len objVal) { return tester.reportNewOptima(output, objVal); },
		[&]() { return Timer::msDuration(steady_clock::now(), endTime); }, randSeed);
	*running = false;

	PackUnequalCircleInSquareTester::Status status = tester.check();

	if ((status.sqaureLen < bestColorNum) && status.isFeasible()) {
		string slnPath(DataFileDir + instanceName + '[' + to_string(status.sqaureLen) + ']' + exeName + OutputFileExt);
		ofstream slnFile(slnPath);
		saveOutput(slnFile, tester.getBestSln());
	}

	string logPath(LogFileDir + exeName + LogFileName);
	static mutex logFileMutex;
	lock_guard<mutex> logFileGuard(logFileMutex);
	ostringstream record;
	record.precision(OutputDigitNum);
	record << instanceName << '\t' << randSeed << '\t' << status.sqaureLen << '\t'
		<< Timer::msDuration(begTime, tester.getReportTime()) << '\t'
		<< status.circleNumDiff << '\t' << status.overlapLen << '\n';
	appendLogLine(logPath, record.str());

	return status;
}

void testOne(istream& inputStream, long long secTimeout, int randSeed,
	const string& exeName, const string& instanceName, Len bestSqaureLen) {
	init();
	PackUnequalCircleInSquare pucs;
	loadInput(inputStream, pucs);
	test(pucs, secTimeout, randSeed, exeName, instanceName, bestSqaureLen);
}

void testAll(const string& exeName) {
	init();

	struct Test {
		int level;
		string name;
		int repeat;
		int minOptRun; // if the number of runs that finds the optima is less than total `minOptRun` of this level, the following levels will be skipped.
		long long secTimeout;
		Len bestSqaureLen;
	};

	// load instance list.
	vector<Test> tests; tests.reserve(EstInstanceNum);
	istringstream baselineStream(File::readAllByte(BaselineFilePath));
	for (Test t; baselineStream >> t.level >> t.name >> t.repeat >> t.minOptRun >> t.secTimeout >> t.bestSqaureLen; tests.push_back(t)) {}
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
	vector<PackUnequalCircleInSquare> inputs(tests.size());
	JobFighter::fightForJob(workerNum, [&](JobFighter::IsJobTaken isJobTaken) {
		for (size_t i = 0; i < tests.size(); ++i) {
			if (isJobTaken()) { continue; }
			istringstream inputStream(tests[i].name);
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

				PackUnequalCircleInSquareTester::Status status = test(inputs[i], tests[i].secTimeout, rgen(), exeName, tests[i].name, tests[i].bestSqaureLen);

				if ((status.sqaureLen <= tests[i].bestSqaureLen + ErrorTolerance) && status.isFeasible()) { --optRunNums[tests[i].level]; }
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
