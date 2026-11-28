// Off-game test for the pure logic.
// Build: g++ -std=c++23 -I<GDReplayFormat>/include -Isrc tests/planner_test.cpp -o planner_test && ./planner_test
#include "../src/Planner.hpp"

#include <cstdio>
#include <cstdlib>

static int g_fail = 0;
#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::printf("FAIL line %d: %s\n", __LINE__, #cond);                       \
            ++g_fail;                                                                 \
        }                                                                             \
    } while (0)

int main() {
    using namespace cc;

    // ---- write a GDR2 file the way Eclipse would, then parse it back ----
    GdrReplay r;
    r.author = "tester";
    r.framerate = 240.0;
    r.platformer = false;
    r.botInfo = gdr::Bot("Eclipse", 1);
    r.levelInfo = gdr::Level("Test Level", 1234);
    r.gameVersion = 22081;
    // P1: click 100, release 110, click 200, release 205
    // P2: click 150, release 160
    r.inputs.push_back(gdr::Input<>(100, 1, false, true));
    r.inputs.push_back(gdr::Input<>(110, 1, false, false));
    r.inputs.push_back(gdr::Input<>(150, 1, true, true));
    r.inputs.push_back(gdr::Input<>(160, 1, true, false));
    r.inputs.push_back(gdr::Input<>(200, 1, false, true));
    r.inputs.push_back(gdr::Input<>(205, 1, false, false));
    auto path = std::filesystem::temp_directory_path() / "cc_test.gdr2";
    auto ex = r.exportData(path);
    CHECK(ex.isOk());

    auto p = parseMacroFile(path);
    CHECK(p.ok);
    if (!p.ok) { std::printf("parse error: %s\n", p.error.c_str()); return 1; }
    auto const& in = p.macro.inputs;
    CHECK(in.size() == 6);
    CHECK(p.macro.levelId == 1234);
    CHECK(p.macro.levelName == "Test Level");
    // sorted by frame, P1/P2 interleaved
    uint64_t want[6] = {100, 110, 150, 160, 200, 205};
    bool wantP2[6] = {false, false, true, true, false, false};
    bool wantDown[6] = {true, false, true, false, true, false};
    for (int i = 0; i < 6; ++i) {
        CHECK(in[i].frame == want[i]);
        CHECK(in[i].player2 == wantP2[i]);
        CHECK(in[i].down == wantDown[i]);
    }

    // ---- shift bounds: can't cross the same player's neighbours ----
    auto b0 = shiftBounds(in, 0); // P1 click @100: no prev, next P1 is 110
    CHECK(b0.lo == 0 && b0.hi == 109);
    auto b1 = shiftBounds(in, 1); // P1 release @110: prev 100, next 200
    CHECK(b1.lo == 101 && b1.hi == 199);
    auto b2 = shiftBounds(in, 2); // P2 click @150: no prev, next P2 is 160
    CHECK(b2.lo == 0 && b2.hi == 159);
    auto b5 = shiftBounds(in, 5); // P1 release @205: prev 200, no next
    CHECK(b5.lo == 201 && b5.hi > 1000000);

    // ---- totals ----
    CHECK(clearanceTotal(0, 0) == 1);
    CHECK(clearanceTotal(2, 3) == 6);
    CHECK(clearanceTotal(7, 7) == 15);

    // ---- palette: listMax 7 gives exactly the sampled colours ----
    for (int t = 1; t <= 7; ++t) {
        RGB c = rowColor(t, 7), e = paletteColor(t - 1);
        CHECK(c.r == e.r && c.g == e.g && c.b == e.b);
    }
    // above the list max -> purple
    RGB c9 = rowColor(9, 7);
    CHECK(c9.r == 130 && c9.g == 0 && c9.b == 176);
    // stretched list: first = red, last = purple, middle in between
    RGB a = rowColor(1, 10), z = rowColor(10, 10), m = rowColor(5, 10);
    CHECK(a.r == 170 && z.b == 176);
    CHECK(m.r != a.r || m.g != a.g || m.b != a.b);

    // ---- csv ----
    std::vector<InputResult> res(in.size());
    res[0] = {true, 0, 3, clearanceTotal(0, 3)};
    res[1] = {true, 2, 1, clearanceTotal(2, 1)};
    auto csv = resultsToCsv(p.macro, res);
    CHECK(csv.find("0,100,1,click,0,3,4") != std::string::npos);
    CHECK(csv.find("1,110,1,release,2,1,4") != std::string::npos);
    CHECK(csv.find("2,150") == std::string::npos); // invalid rows skipped

    // ---- bad input ----
    auto bad = parseMacroFile("/nonexistent/file.gdr2");
    CHECK(!bad.ok);

    std::printf(g_fail ? "%d FAILED\n" : "all tests passed\n", g_fail);
    return g_fail ? 1 : 0;
}
