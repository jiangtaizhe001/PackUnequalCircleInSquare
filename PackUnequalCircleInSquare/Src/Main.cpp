#include "PackUnequalCircleInSquare.h"
#include "Util.h"


using namespace std;
using namespace std::chrono;
using namespace szx;

namespace szx {

void testOne(istream& inputStream, long long secTimeout, int randSeed,
	const string& exeName, const string& instanceName, Len bestSquareLen);
void testAll(const string& exeName);

}


int main(int argc, char* argv[]) {
	string exeName(File::extractFileName(argv[0]));
	exeName = exeName.substr(0, exeName.size() - string(".exe").size()); // drop ".exe".

	if (argc > 2) {
		long long secTimeout = atoll(argv[1]);
		int randSeed = atoi(argv[2]);
		string instanceName((argc > 3) ? argv[3] : "?");
		Len bestSquareLen = (argc > 4) ? atoi(argv[4]) : 0;
		testOne(cin, secTimeout, randSeed, exeName, instanceName, bestSquareLen);
	} else {
		testAll(exeName);
	}
	return 0;
}
