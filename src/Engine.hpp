#pragma once
#include <Geode/Geode.hpp>

#include "Macro.hpp"
#include "Overlay.hpp"
#include "Planner.hpp"

#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace cc {

enum class Phase { Idle, Scan, Branch, Playing };

// Settings are copied once at the start of a run so changing them mid-run can't corrupt it.
struct RunCfg {
    int maxBack = 7;
    int maxFwd = 7;
    int step = 1;
    int listMax = 7;
    int horizon = 240;
    int frameOffset = 0;
    int budgetMs = 20;
    int maxLabels = 500;
    bool stopEarly = false;
    bool earlyExit = true;
    bool exactMode = false;
    bool autoOffset = true;
    bool autoPlay = true;
    bool exportCsv = true;
    bool testClicks = true;
    bool testReleases = true;
    bool testP1 = true;
    bool testP2 = true;
    bool showList = true;
    bool showNumbers = true;
    float listScale = 0.55f;
    float numberScale = 0.45f;
    int numberOpacity = 255;
};

class Engine {
public:
    static Engine& get();

    // ---- macro ----
    std::string loadMacro(std::filesystem::path const& path); // "" on success, else error text
    bool hasMacro() const { return m_hasMacro; }
    bool hasResults() const { return m_hasResults; }
    std::string summary() const;

    // ---- requests from the pause menu ----
    void requestAnalyze() { m_pendingAnalyze = true; }
    void requestPlay() { m_pendingPlay = true; }
    void stopPlaying();

    // ---- queries used by hooks ----
    Phase phase() const { return m_phase; }
    bool analyzing() const { return m_phase == Phase::Scan || m_phase == Phase::Branch; }
    bool wantsUpdate() const { return m_pendingAnalyze || m_pendingPlay || analyzing(); }
    bool ticking() const { return m_phase != Phase::Idle; }
    bool locksInput() const { return m_phase != Phase::Idle; }

    // ---- hook entry points ----
    void onSetup(PlayLayer* pl);
    void onReset(PlayLayer* pl);
    void onPause(PlayLayer* pl, bool unfocused);
    void onQuit(PlayLayer* pl);
    void drive(PlayLayer* pl, float dt, std::function<void(float)> const& step);
    void onPreTick(PlayLayer* pl);
    void onPostTick(PlayLayer* pl);
    bool onDestroyPlayer(PlayLayer* pl, GameObject* obj); // true => swallow
    bool onLevelEnd(PlayLayer* pl);                       // true => swallow

private:
    struct TickState {
        float x1 = 0, y1 = 0, v1 = 0, x2 = 0, y2 = 0, v2 = 0;
        uint16_t f1 = 0, f2 = 0;
        bool dual = false;
        bool valid = false;
    };
    struct Snapshot {
        geode::Ref<CheckpointObject> cp;
        int64_t tick = 0;
        size_t cursor = 0;
        bool held[2] = {false, false};
        uint64_t seed = 0;
    };
    enum class ScanState { Running, Failed, Done };
    enum class BS { Advance, Capture, Testing, TestDone, Diverged };
    enum class Outcome { None, Died, Survived };
    struct Job {
        size_t input = 0;
        int64_t f = 0;
        Bounds b{0, 0};
        int dir = 0; // 0 = earlier, 1 = later, 2 = done
        int k = 1;
        int curD = 0;
        int earlier = 0;
        int later = 0;
    };

    // flow
    void beginAnalysis(PlayLayer* pl);
    void beginPlay(PlayLayer* pl);
    void startRun(PlayLayer* pl);
    void initRunState();
    void afterStep(PlayLayer* pl);
    void onScanFailed(PlayLayer* pl);
    void onScanDone(PlayLayer* pl);
    void onCaptured(PlayLayer* pl);
    void onTestDone(PlayLayer* pl);
    void startInputTests(PlayLayer* pl);
    bool launchNextTest(PlayLayer* pl);
    void finishInput(PlayLayer* pl);
    void finishAnalysis(PlayLayer* pl);
    void fail(std::string const& msg);
    void cancel(std::string const& why);

    // simulation helpers
    void inject(PlayLayer* pl, int64_t t);
    void takeSnapshot(PlayLayer* pl, int64_t t);
    void restoreSnapshot(PlayLayer* pl);
    void evaluateTest(PlayLayer* pl);
    TickState capture(PlayLayer* pl) const;
    static bool sameState(TickState const& a, TickState const& b);
    int64_t branchTickFor(size_t input) const;

    // playback / ui helpers
    void onPlayedInput(PlayLayer* pl, size_t idx);
    void spawnLabel(PlayLayer* pl, int total);
    void clearLabels();
    void resetCounts();
    Overlay* overlay(PlayLayer* pl);
    void setStatus(std::string const& s);
    void muteAudio();
    void unmuteAudio();
    RunCfg readCfg() const;

    // macro + results
    Macro m_macro;
    bool m_hasMacro = false;
    std::vector<InputResult> m_results;
    bool m_hasResults = false;

    // run state
    Phase m_phase = Phase::Idle;
    bool m_pendingAnalyze = false;
    bool m_pendingPlay = false;
    RunCfg m_cfg;
    std::vector<MacroInput> m_sched;
    size_t m_cursor = 0;
    bool m_held[2] = {false, false};
    int64_t m_p0 = 0;
    bool m_p0Valid = false;
    int64_t m_t = 0;
    bool m_died = false;
    bool m_completed = false;
    bool m_internalReset = false;
    int m_offset = 0;
    std::vector<int> m_offsetCandidates;
    size_t m_offsetIdx = 0;
    int64_t m_lastInputFrame = 0;
    int64_t m_lastTick = 0;
    int64_t m_failTick = 0;
    int64_t m_lastProgress = -1;
    int m_stall = 0;
    int m_logged = 0;

    // scan pass
    std::vector<TickState> m_base;
    ScanState m_scan = ScanState::Running;

    // branch pass
    BS m_bs = BS::Advance;
    Snapshot m_snap;
    int64_t m_branchTick = 0;
    bool m_snapTaken = false;
    std::vector<size_t> m_order;
    size_t m_orderPos = 0;
    Job m_job;
    Outcome m_outcome = Outcome::None;
    int64_t m_testEnd = 0;
    int64_t m_convFrom = 0;
    int m_conv = 0;
    size_t m_testsRun = 0;

    // ui
    geode::Ref<Overlay> m_overlay;
    std::vector<int> m_counts;
    std::deque<geode::Ref<cocos2d::CCLabelBMFont>> m_labels;
    std::string m_status;
    std::string m_shownStatus;
    bool m_muted = false;
    float m_savedMusic = 1.f;
    float m_savedSfx = 1.f;
};

} // namespace cc
