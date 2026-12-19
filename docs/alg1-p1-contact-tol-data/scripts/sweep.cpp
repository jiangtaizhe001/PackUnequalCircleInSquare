#include "../../../PackUnequalCircleInSquare/Src/PackUnequalCircleInSquare.cpp"
#include <fstream>
#include <sstream>
#include <chrono>
#include <cstdio>
#include <iomanip>
using namespace szx;
using namespace szx::jtz;

struct Snap { common::Layout lay; std::vector<Coord> a; Coord sGeo; };

static std::vector<std::pair<std::string,std::vector<Snap>>> loadFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) return {};
    std::vector<Snap> snaps;
    std::string line;
    Snap cur; int state = 0; int n = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        std::string tag; ss >> tag;
        if (tag == "S") {
            if (state == 3) snaps.push_back(cur);
            cur = Snap(); ss >> n >> cur.lay.s >> cur.sGeo;
            cur.lay.p.resize(n); cur.a.resize(n); state = 1;
        } else if (tag == "A") {
            for (int i = 0; i < n; ++i) ss >> cur.a[i];
            state = 2;
        } else if (tag == "P") {
            for (int i = 0; i < n; ++i) { ss >> cur.lay.p[i][0] >> cur.lay.p[i][1]; }
            state = 3;
        }
    }
    if (state == 3) snaps.push_back(cur);
    return {{path, snaps}};
}

int main(int argc, char** argv) {
    // argv[1] = output csv, argv[2..] = snapshot files
    if (argc < 3) return 1;
    std::ofstream out(argv[1]);
    out << "instance,snapshot,n,s,sGeo,kind,tol,tol_over_sGeo,v1,v1_over_n,v2,edges,wall_contacts,avg_degree,components,isolated,find_us\n";
    std::vector<Coord> absTols = {1e-8,3e-8,1e-7,3e-7,1e-6,3e-6,1e-5,3e-5,1e-4,3e-4,1e-3,3e-3,1e-2};
    std::vector<Coord> relKs   = {1e-6,3e-6,1e-5,3e-5,1e-4,3e-4,1e-3};
    auto rest = []() -> long long { return 1000000000LL; };
    common::Params prDefault; // Stage-0 original experiment setting: adaptive on, cap 1e-2
    prDefault.useAdaptiveContactTol = true;
    prDefault.contactTolMax = 1e-2;
    int lines = 0;
    for (int fi = 2; fi < argc; ++fi) {
        std::string path = argv[fi];
        std::string inst = path;
        auto slash = inst.find_last_of("/\\");
        if (slash != std::string::npos) inst = inst.substr(slash + 1);
        auto snaps = loadFile(path)[0].second;
        for (size_t si = 0; si < snaps.size(); ++si) {
            const Snap& sn = snaps[si];
            const int n = static_cast<int>(sn.a.size());
            struct Item { std::string kind; Coord tol; };
            std::vector<Item> items;
            for (Coord t : absTols) items.push_back({"abs", t});
            for (Coord k : relKs) items.push_back({"rel", k * sn.sGeo});
            // also report current adaptive selection
            {
                moves::ContactTolChoice ch = moves::chooseContactTolerance(sn.lay, sn.a, sn.sGeo, prDefault, rest);
                items.push_back({"adaptive_cur", ch.tol});
            }
            for (const auto& it : items) {
                std::vector<moves::Void> v1;
                auto t0 = std::chrono::steady_clock::now();
                moves::findVoids(sn.lay, sn.a, sn.sGeo, it.tol, v1, rest);
                auto t1 = std::chrono::steady_clock::now();
                double us = std::chrono::duration<double, std::micro>(t1 - t0).count();
                auto v2 = moves::selectNonOverlappingVoids(v1, rest);
                moves::ContactInfo ci = moves::buildContactInfo(sn.lay, sn.a, it.tol, rest);
                int edges = 0, walls = 0, isolated = 0;
                for (int i = 0; i < n; ++i) { edges += ci.pairContacts[i]; walls += ci.wallContacts[i]; }
                edges /= 2;
                // components over pair-contact graph including isolated nodes
                std::vector<int> comp(n, -1);
                int ncomp = 0;
                for (int i = 0; i < n; ++i) {
                    if (comp[i] != -1) continue;
                    std::vector<int> st = {i}; comp[i] = ncomp;
                    while (!st.empty()) {
                        int u = st.back(); st.pop_back();
                        for (int v : ci.adj[u]) if (comp[v] == -1) { comp[v] = ncomp; st.push_back(v); }
                    }
                    ++ncomp;
                }
                for (int i = 0; i < n; ++i) if (ci.pairContacts[i] == 0) ++isolated;
                out << inst << "," << si << "," << n << "," << std::setprecision(17) << sn.lay.s << ","
                    << sn.sGeo << "," << it.kind << "," << it.tol << ","
                    << (sn.sGeo > 0 ? it.tol / sn.sGeo : 0) << "," << v1.size() << ","
                    << (static_cast<double>(v1.size()) / n) << "," << v2.size() << ","
                    << edges << "," << walls << "," << (n ? 2.0 * edges / n : 0) << ","
                    << ncomp << "," << isolated << "," << us << "\n";
                ++lines;
            }
        }
    }
    printf("rows=%d\n", lines);
    return 0;
}
