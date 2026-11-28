#include "Engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>

using namespace geode::prelude;

namespace cc {

namespace {
constexpr float kTickDt = 1.f / 240.f;
constexpr int64_t kMaxTicks = 240 * 60 * 30; // give up on a 30 minute baseline
constexpr int64_t kReuseGap = 8;             // reuse a snapshot if the next input is this close
int64_t g_pp = 0;                            // raw progress since run start (2 units per tick)
int g_logged = 0;                            // how many injected inputs were logged this run
// GD 2.2081 advances m_gameState.m_currentProgress TWICE per physics tick; GDR2 macro frames are
// m_currentProgress / 2 (ToastyReplay does exactly this for plain GDR playback).
constexpr int kProgressPerTick = 2;
constexpr int kStallLimit = 2000;            // steps without the tick counter moving
constexpr int64_t kTailTicks = 720;          // alive this long after the last input => macro "finished"
} // namespace

Engine& Engine::get() {
    static Engine inst;
    return inst;
}

// ------------------------------------------------------------------ settings

RunCfg Engine::readCfg() const {
    auto* m = Mod::get();
    auto I = [&](char const* k) { return static_cast<int>(m->getSettingValue<int64_t>(k)); };
    auto B = [&](char const* k) { return m->getSettingValue<bool>(k); };
    auto D = [&](char const* k) { return static_cast<float>(m->getSettingValue<double>(k)); };

    RunCfg c;
    c.maxBack = std::max(0, I("max-back"));
    c.maxFwd = std::max(0, I("max-forward"));
    c.step = std::max(1, I("step-size"));
    c.listMax = std::max(1, I("list-max"));
    c.horizon = std::max(0, I("verify-horizon"));
    c.frameOffset = I("frame-offset");
    c.budgetMs = std::max(1, I("budget-ms"));
    c.maxLabels = std::max(1, I("max-labels"));
    c.stopEarly = B("stop-early");
    c.earlyExit = B("early-exit");
    c.exactMode = B("exact-mode");
    c.autoOffset = B("auto-offset");
    c.autoPlay = B("auto-play");
    c.exportCsv = B("export-csv");
    c.testClicks = B("test-clicks");
    c.testReleases = B("test-releases");
    c.testP1 = B("test-p1");
    c.testP2 = B("test-p2");
    c.showList = B("show-list");
    c.showNumbers = B("show-numbers");
    c.listScale = std::clamp(D("list-scale"), 0.2f, 1.5f);
    c.numberScale = std::clamp(D("number-scale"), 0.1f, 2.f);
    c.numberOpacity = std::clamp(I("number-opacity"), 0, 255);
    return c;
}

// ------------------------------------------------------------------ macro

std::string Engine::loadMacro(std::filesystem::path const& path) {
    auto parsed = parseMacroFile(path);
    if (!parsed.ok) return parsed.error;
    m_macro = std::move(parsed.macro);
    m_hasMacro = true;
    m_results.assign(m_macro.inputs.size(), InputResult{});
    m_hasResults = false;
    m_status.clear();
    return "";
}

std::string Engine::summary() const {
    if (!m_hasMacro) return "No macro loaded";
    std::string s = m_macro.fileName + " | " + std::to_string(m_macro.inputs.size()) + " inputs";
    s += m_hasResults ? " | analysed" : " | not analysed";
    return s;
}

// ------------------------------------------------------------------ ui helpers

Overlay* Engine::overlay(PlayLayer* pl) {
    if (m_overlay) return m_overlay.data();
    auto o = Overlay::create();
    if (!o) return nullptr;
    pl->addChild(o, 1000);
    m_overlay = o;
    return o;
}

void Engine::setStatus(std::string const& s) {
    m_status = s;
    if (s == m_shownStatus) return;
    if (m_overlay) {
        m_overlay->setStatus(s);
        m_shownStatus = s;
    }
}

void Engine::resetCounts() {
    std::fill(m_counts.begin(), m_counts.end(), 0);
    if (m_overlay) m_overlay->resetCounts();
}

void Engine::clearLabels() {
    for (auto& l : m_labels) {
        if (l) l->removeFromParent();
    }
    m_labels.clear();
}

void Engine::spawnLabel(PlayLayer* pl, int total) {
    if (!pl->m_player1 || !pl->m_objectLayer) return;
    // In dual mode the number always goes on player 1.
    auto lbl = CCLabelBMFont::create(std::to_string(total).c_str(), "bigFont.fnt");
    if (!lbl) return;
    RGB c = rowColor(total, m_cfg.listMax);
    lbl->setColor({c.r, c.g, c.b});
    lbl->setScale(m_cfg.numberScale);
    lbl->setOpacity(static_cast<GLubyte>(m_cfg.numberOpacity));
    lbl->setPosition(pl->m_player1->getPosition()); // on the icon, drawn in front of it
    pl->m_objectLayer->addChild(lbl, 9999);
    m_labels.push_back(lbl);
    while (static_cast<int>(m_labels.size()) > m_cfg.maxLabels) {
        m_labels.front()->removeFromParent();
        m_labels.pop_front();
    }
}

void Engine::muteAudio() {
    if (m_muted) return;
    auto* fmod = FMODAudioEngine::sharedEngine();
    m_savedMusic = fmod->m_musicVolume;
    m_savedSfx = fmod->m_sfxVolume;
    fmod->setBackgroundMusicVolume(0.f);
    fmod->setEffectsVolume(0.f);
    m_muted = true;
}

void Engine::unmuteAudio() {
    if (!m_muted) return;
    auto* fmod = FMODAudioEngine::sharedEngine();
    fmod->setBackgroundMusicVolume(m_savedMusic);
    fmod->setEffectsVolume(m_savedSfx);
    m_muted = false;
}

// ------------------------------------------------------------------ lifecycle hooks

void Engine::onSetup(PlayLayer* pl) {
    if (m_phase != Phase::Idle) cancel("");
    m_cfg = readCfg();
    m_counts.assign(static_cast<size_t>(m_cfg.listMax) + 1, 0);
    m_labels.clear();
    m_shownStatus.clear();
    m_overlay = nullptr; // previous level's overlay (if any) belongs to a dead layer
    if (auto* o = overlay(pl)) {
        o->rebuild(m_cfg.listMax, m_cfg.listScale);
        o->setListVisible(m_cfg.showList && m_hasResults);
        o->setStatus(m_status);
        m_shownStatus = m_status;
    }
}

void Engine::onReset(PlayLayer* pl) {
    (void)pl;
    if (m_internalReset) return;
    if (m_phase == Phase::Playing) {
        initRunState();
        resetCounts();
        clearLabels();
    } else if (!analyzing()) {
        resetCounts();
        clearLabels();
    }
}

void Engine::onPause(PlayLayer* pl, bool unfocused) {
    (void)pl;
    if (unfocused) return;
    if (analyzing()) cancel("Analysis cancelled (game paused)");
}

void Engine::onQuit(PlayLayer* pl) {
    (void)pl;
    if (m_phase != Phase::Idle) cancel("");
    m_pendingAnalyze = m_pendingPlay = false;
    clearLabels();
    m_overlay = nullptr;
    m_shownStatus.clear();
}

void Engine::stopPlaying() {
    if (m_phase != Phase::Playing) return;
    m_phase = Phase::Idle;
    clearLabels();
    setStatus("Stopped");
}

void Engine::cancel(std::string const& why) {
    unmuteAudio();
    m_snap = Snapshot{};
    m_phase = Phase::Idle;
    m_pendingAnalyze = m_pendingPlay = false;
    if (!why.empty()) {
        setStatus(why);
        Notification::create(why, NotificationIcon::Warning)->show();
    }
}

void Engine::fail(std::string const& msg) {
    unmuteAudio();
    m_snap = Snapshot{};
    m_phase = Phase::Idle;
    setStatus("Error: " + msg);
    FLAlertLayer::create("Clearance Checker", msg.c_str(), "OK")->show();
}

// ------------------------------------------------------------------ run control

void Engine::initRunState() {
    g_logged = 0;
    m_sched = m_macro.inputs;
    m_cursor = 0;
    m_held[0] = m_held[1] = false;
    m_died = m_completed = false;
}

void Engine::startRun(PlayLayer* pl) {
    m_internalReset = true;
    pl->resetLevelFromStart();
    m_internalReset = false;
    initRunState();
    m_lastProgress = -1;
    m_stall = 0;
    if (m_phase == Phase::Scan) {
        m_base.clear();
        m_scan = ScanState::Running;
    } else if (m_phase == Phase::Branch) {
        m_bs = BS::Advance;
        m_snapTaken = false;
        m_branchTick = branchTickFor(m_order[m_orderPos]);
    } else if (m_phase == Phase::Playing) {
        resetCounts();
        clearLabels();
    }
}

int64_t Engine::branchTickFor(size_t input) const {
    int64_t t = static_cast<int64_t>(m_macro.inputs[input].frame) + m_offset - m_cfg.maxBack;
    return std::max<int64_t>(0, t);
}

void Engine::beginAnalysis(PlayLayer* pl) {
    if (!m_hasMacro) {
        Notification::create("Load a macro first", NotificationIcon::Warning)->show();
        return;
    }
    m_cfg = readCfg();
    if (m_macro.levelId != 0 && pl->m_level && pl->m_level->m_levelID.value() != static_cast<int>(m_macro.levelId)) {
        Notification::create("Macro was recorded on a different level ID", NotificationIcon::Warning)->show();
    }

    m_results.assign(m_macro.inputs.size(), InputResult{});
    m_hasResults = false;
    m_lastInputFrame = static_cast<int64_t>(m_macro.inputs.back().frame);

    m_offsetCandidates.clear();
    int base = m_cfg.frameOffset;
    m_offsetCandidates.push_back(base);
    if (m_cfg.autoOffset) {
        for (int d : {1, -1, 2, -2}) m_offsetCandidates.push_back(base + d);
    }
    m_offsetIdx = 0;
    m_offset = m_offsetCandidates[0];
    m_p0Valid = false;

    if (auto* o = overlay(pl)) {
        o->rebuild(m_cfg.listMax, m_cfg.listScale);
        o->setListVisible(false);
    }
    m_counts.assign(static_cast<size_t>(m_cfg.listMax) + 1, 0);

    muteAudio();
    m_phase = Phase::Scan;
    setStatus("Scanning baseline...");
    startRun(pl);
}

void Engine::beginPlay(PlayLayer* pl) {
    if (!m_hasMacro || !m_hasResults) {
        Notification::create("Analyze a macro first", NotificationIcon::Warning)->show();
        return;
    }
    m_cfg = readCfg();
    m_counts.assign(static_cast<size_t>(m_cfg.listMax) + 1, 0);
    if (auto* o = overlay(pl)) {
        o->rebuild(m_cfg.listMax, m_cfg.listScale);
        o->setListVisible(m_cfg.showList);
    }
    m_p0Valid = false;
    m_phase = Phase::Playing;
    setStatus("Playing macro");
    startRun(pl);
}

void Engine::drive(PlayLayer* pl, float dt, std::function<void(float)> const& step) {
    if (m_pendingAnalyze) {
        m_pendingAnalyze = false;
        beginAnalysis(pl);
    } else if (m_pendingPlay) {
        m_pendingPlay = false;
        beginPlay(pl);
    }

    if (!analyzing()) {
        step(dt);
        return;
    }

    using clock = std::chrono::steady_clock;
    auto t0 = clock::now();
    auto budget = std::chrono::milliseconds(m_cfg.budgetMs);

    while (analyzing()) {
        if (!pl->m_started) pl->startGame();
        step(kTickDt);
        afterStep(pl);

        int64_t p = static_cast<int64_t>(pl->m_gameState.m_currentProgress);
        if (p == m_lastProgress) {
            if (++m_stall > kStallLimit) {
                fail("The level never started ticking. Try restarting the level and analyzing again.");
                break;
            }
        } else {
            m_stall = 0;
            m_lastProgress = p;
        }
        if (clock::now() - t0 >= budget) break;
    }

    if (m_phase == Phase::Scan) {
        setStatus("Scanning baseline | offset " + std::to_string(m_offset) + " | tick " +
                  std::to_string(m_t) + " | inputs applied " + std::to_string(m_cursor) + "/" +
                  std::to_string(m_sched.size()));
    } else if (m_phase == Phase::Branch) {
        setStatus("Analyzing input " + std::to_string(m_orderPos + 1) + "/" +
                  std::to_string(m_order.size()) + " | " + std::to_string(m_testsRun) + " tests | tick " +
                  std::to_string(m_t));
    }
}

// ------------------------------------------------------------------ per-tick

Engine::TickState Engine::capture(PlayLayer* pl) const {
    TickState s;
    auto grab = [](PlayerObject* p, float& x, float& y, float& v, uint16_t& f) {
        if (!p) return;
        x = p->getPositionX();
        y = p->getPositionY();
        v = static_cast<float>(p->m_yVelocity);
        f = 0;
        if (p->m_isOnGround) f |= 1u << 0;
        if (p->m_isUpsideDown) f |= 1u << 1;
        if (p->m_isShip) f |= 1u << 2;
        if (p->m_isBall) f |= 1u << 3;
        if (p->m_isBird) f |= 1u << 4;
        if (p->m_isDart) f |= 1u << 5;
        if (p->m_isRobot) f |= 1u << 6;
        if (p->m_isSpider) f |= 1u << 7;
        if (p->m_isSwing) f |= 1u << 8;
        if (p->m_isDashing) f |= 1u << 9;
        if (p->m_isSideways) f |= 1u << 10;
        if (p->m_jumpBuffered) f |= 1u << 11;
    };
    grab(pl->m_player1, s.x1, s.y1, s.v1, s.f1);
    s.dual = pl->m_gameState.m_isDualMode;
    if (s.dual) grab(pl->m_player2, s.x2, s.y2, s.v2, s.f2);
    s.valid = true;
    return s;
}

bool Engine::sameState(TickState const& a, TickState const& b) {
    auto eq = [](float p, float q) { return std::fabs(p - q) < 0.001f; };
    if (a.dual != b.dual) return false;
    if (!eq(a.x1, b.x1) || !eq(a.y1, b.y1) || !eq(a.v1, b.v1) || a.f1 != b.f1) return false;
    if (a.dual && (!eq(a.x2, b.x2) || !eq(a.y2, b.y2) || !eq(a.v2, b.v2) || a.f2 != b.f2)) return false;
    return true;
}

void Engine::inject(PlayLayer* pl, int64_t t) {
    while (m_cursor < m_sched.size() && static_cast<int64_t>(m_sched[m_cursor].frame) + m_offset <= t) {
        auto const in = m_sched[m_cursor];
        if (g_logged < 6) {
            ++g_logged;
            log::info("inject #{}: frame={} (+offset {}) tick={} progress={} down={} p2={}",
                      m_cursor, in.frame, m_offset, t, static_cast<int64_t>(pl->m_gameState.m_currentProgress), in.down, in.player2);
        }
        // NOTE: despite the binding's parameter name, this argument is "is player 2"
        // (xdBot and ToastyReplay both pass the macro's player2 flag straight through).
        pl->handleButton(in.down, in.button, in.player2);
        m_held[in.player2 ? 1 : 0] = in.down;
        if (m_phase == Phase::Playing) onPlayedInput(pl, m_cursor);
        ++m_cursor;
    }
}

void Engine::onPlayedInput(PlayLayer* pl, size_t idx) {
    if (idx >= m_results.size() || !m_results[idx].valid) return;
    int total = m_results[idx].total;
    if (total >= 1 && total <= m_cfg.listMax && static_cast<size_t>(total) < m_counts.size()) {
        ++m_counts[static_cast<size_t>(total)];
        if (m_overlay) m_overlay->setCount(total, m_counts[static_cast<size_t>(total)]);
    }
    if (m_cfg.showNumbers) spawnLabel(pl, total);
}

void Engine::onPreTick(PlayLayer* pl) {
    int64_t p = static_cast<int64_t>(pl->m_gameState.m_currentProgress);
    if (!m_p0Valid) {
        m_p0 = p;
        m_p0Valid = true;
    }
    if (p < m_p0) m_p0 = p; // progress went backwards (reset); re-base
    int64_t pp = p - m_p0;  // raw progress units since the run started
    g_pp = pp;
    int64_t t = pp / kProgressPerTick; // physics tick == macro frame
    m_t = t;

    switch (m_phase) {
        case Phase::Scan:
            if (m_scan == ScanState::Running) this->inject(pl, t);
            break;
        case Phase::Branch:
            if (m_bs == BS::Advance) {
                if (!m_snapTaken && t >= m_branchTick) {
                    this->takeSnapshot(pl, t);
                    m_snapTaken = true;
                    m_bs = BS::Capture;
                    return;
                }
                this->inject(pl, t);
            } else if (m_bs == BS::Testing) {
                this->inject(pl, t);
            }
            break;
        case Phase::Playing:
            this->inject(pl, t);
            break;
        default:
            break;
    }
}

void Engine::onPostTick(PlayLayer* pl) {
    int64_t t = m_t;
    if (m_phase == Phase::Scan) {
        if (m_scan != ScanState::Running) return;
        if (g_pp >= 0) {
            if (static_cast<size_t>(g_pp) >= m_base.size()) m_base.resize(static_cast<size_t>(g_pp) + 4096);
            m_base[static_cast<size_t>(g_pp)] = this->capture(pl);
        }
        if (m_died) {
            m_failTick = t;
            m_scan = ScanState::Failed;
        } else if (m_completed || t > m_lastInputFrame + m_offset + kTailTicks) {
            m_lastTick = t;
            m_scan = ScanState::Done;
        } else if (t > kMaxTicks) {
            m_failTick = t;
            m_scan = ScanState::Failed;
        }
        return;
    }
    if (m_phase != Phase::Branch) return;

    if (m_bs == BS::Advance) {
        // The baseline must behave exactly like the scan pass did.
        if (m_died || m_completed || t > m_lastTick + 10) m_bs = BS::Diverged;
    } else if (m_bs == BS::Testing) {
        this->evaluateTest(pl);
    }
}

void Engine::evaluateTest(PlayLayer* pl) {
    int64_t t = m_t;
    if (m_died) {
        m_outcome = Outcome::Died;
        m_bs = BS::TestDone;
        return;
    }
    if (m_completed || t >= m_testEnd || t > m_lastTick + 5) {
        m_outcome = Outcome::Survived;
        m_bs = BS::TestDone;
        return;
    }
    if (m_cfg.earlyExit && t > m_convFrom && g_pp >= 0 && static_cast<size_t>(g_pp) < m_base.size() &&
        m_base[static_cast<size_t>(g_pp)].valid) {
        if (sameState(this->capture(pl), m_base[static_cast<size_t>(g_pp)])) {
            if (++m_conv >= 3) {
                m_outcome = Outcome::Survived;
                m_bs = BS::TestDone;
            }
        } else {
            m_conv = 0;
        }
    }
}

bool Engine::onDestroyPlayer(PlayLayer* pl, GameObject* obj) {
    if (!analyzing()) return false;
    if (obj && obj == pl->m_anticheatSpike) return false; // let GD's own anti-cheat spike behave
    m_died = true;
    return true;
}

bool Engine::onLevelEnd(PlayLayer* pl) {
    (void)pl;
    if (!analyzing()) return false;
    m_completed = true;
    return true;
}

// ------------------------------------------------------------------ snapshots

void Engine::takeSnapshot(PlayLayer* pl, int64_t t) {
    m_snap.cp = pl->createCheckpoint();
    m_snap.tick = t;
    m_snap.cursor = m_cursor;
    m_snap.held[0] = m_held[0];
    m_snap.held[1] = m_held[1];
    m_snap.seed = pl->m_randomSeed;
}

static void syncHold(PlayLayer* pl, PlayerObject* p, bool isP1, bool want) {
    if (!p) return;
    bool cur = false;
    auto it = p->m_holdingButtons.find(1);
    if (it != p->m_holdingButtons.end()) cur = it->second;
    if (cur != want) pl->handleButton(want, 1, !isP1); // argument means "is player 2"
}

void Engine::restoreSnapshot(PlayLayer* pl) {
    m_internalReset = true;
    if (!m_snap.cp) {
        pl->resetLevelFromStart(); // exact mode: replay from the very start
    } else {
        pl->resetLevel();
        pl->loadFromCheckpoint(m_snap.cp);
        pl->m_randomSeed = m_snap.seed;
    }
    m_internalReset = false;

    m_held[0] = m_held[1] = false;
    if (m_snap.cp) {
        syncHold(pl, pl->m_player1, true, m_snap.held[0]);
        if (pl->m_gameState.m_isDualMode) syncHold(pl, pl->m_player2, false, m_snap.held[1]);
        m_held[0] = m_snap.held[0];
        m_held[1] = m_snap.held[1];
    }
    m_died = m_completed = false;
    if (!pl->m_started) pl->startGame();
}

// ------------------------------------------------------------------ analysis flow

void Engine::afterStep(PlayLayer* pl) {
    if (m_phase == Phase::Scan) {
        if (m_scan == ScanState::Failed) this->onScanFailed(pl);
        else if (m_scan == ScanState::Done) this->onScanDone(pl);
    } else if (m_phase == Phase::Branch) {
        switch (m_bs) {
            case BS::Capture:
                this->onCaptured(pl);
                break;
            case BS::TestDone:
                this->onTestDone(pl);
                break;
            case BS::Diverged:
                this->fail("The replay behaved differently during analysis than on the first pass. "
                           "The level is probably not deterministic (random triggers?). "
                           "Try Exact Mode in the settings.");
                break;
            default:
                break;
        }
    }
}

void Engine::onScanFailed(PlayLayer* pl) {
    log::warn("scan failed: died at tick {} with offset {} ({} of {} inputs applied)", m_failTick, m_offset,
              m_cursor, m_sched.size());
    if (m_offsetIdx + 1 < m_offsetCandidates.size()) {
        m_offset = m_offsetCandidates[++m_offsetIdx];
        m_p0Valid = false;
        this->startRun(pl);
        return;
    }
    this->fail("The macro died at tick " + std::to_string(m_failTick) +
               " when replayed unchanged (tried frame offsets near " +
               std::to_string(m_cfg.frameOffset) +
               "). It may be for a different level, or recorded with different settings.");
}

void Engine::onScanDone(PlayLayer* pl) {
    log::info("scan ok: finished at tick {} with offset {}", m_lastTick, m_offset);
    m_order.clear();
    for (size_t i = 0; i < m_macro.inputs.size(); ++i) {
        auto const& in = m_macro.inputs[i];
        if (in.down ? !m_cfg.testClicks : !m_cfg.testReleases) continue;
        if (in.player2 ? !m_cfg.testP2 : !m_cfg.testP1) continue;
        m_order.push_back(i);
    }
    if (m_order.empty()) {
        this->fail("No inputs to test - check the click/release and player settings.");
        return;
    }
    m_orderPos = 0;
    m_testsRun = 0;
    m_snap = Snapshot{};
    m_phase = Phase::Branch;
    if (m_cfg.exactMode) {
        this->startInputTests(pl);
    } else {
        this->startRun(pl); // restart the level; branch pass advances the baseline to each branch point
    }
}

void Engine::onCaptured(PlayLayer* pl) {
    if (!m_snap.cp) {
        this->fail("Could not create a checkpoint snapshot. Try Exact Mode in the settings.");
        return;
    }
    this->startInputTests(pl); // each test restores the snapshot itself
}

void Engine::startInputTests(PlayLayer* pl) {
    size_t i = m_order[m_orderPos];
    m_job = Job{};
    m_job.input = i;
    m_job.f = static_cast<int64_t>(m_macro.inputs[i].frame);
    m_job.b = shiftBounds(m_macro.inputs, i);
    if (!this->launchNextTest(pl)) this->finishInput(pl);
}

bool Engine::launchNextTest(PlayLayer* pl) {
    for (;;) {
        if (m_job.dir >= 2) return false;
        if (m_cfg.stopEarly && 1 + m_job.earlier + m_job.later > m_cfg.listMax) {
            m_job.dir = 2;
            return false;
        }
        int d = m_job.k * m_cfg.step;
        int lim = (m_job.dir == 0) ? m_cfg.maxBack : m_cfg.maxFwd;
        int64_t nf = m_job.f + (m_job.dir == 0 ? -d : d);
        if (d > lim || nf < m_job.b.lo || nf > m_job.b.hi) {
            ++m_job.dir;
            m_job.k = 1;
            continue;
        }
        m_job.curD = d;

        // Build the shifted schedule from the snapshot's position onward.
        constexpr int64_t kInf = std::numeric_limits<int64_t>::max();
        int64_t limit = (m_cfg.horizon > 0) ? std::max(m_job.f, nf) + m_cfg.horizon : kInf;
        auto const& ins = m_macro.inputs;
        std::vector<MacroInput> s;
        for (size_t k = m_snap.cursor; k < ins.size(); ++k) {
            MacroInput in = ins[k];
            if (k == m_job.input) in.frame = static_cast<uint64_t>(nf);
            else if (static_cast<int64_t>(in.frame) > limit) break;
            s.push_back(in);
        }
        std::stable_sort(s.begin(), s.end(),
                         [](MacroInput const& a, MacroInput const& b) { return a.frame < b.frame; });

        this->restoreSnapshot(pl);
        m_sched = std::move(s);
        m_cursor = 0;
        m_outcome = Outcome::None;
        m_testEnd = (limit == kInf) ? kInf : limit + m_offset;
        m_convFrom = std::max(m_job.f, nf) + m_offset;
        m_conv = 0;
        m_bs = BS::Testing;
        return true;
    }
}

void Engine::onTestDone(PlayLayer* pl) {
    ++m_testsRun;
    if (m_outcome == Outcome::Survived) {
        if (m_job.dir == 0) m_job.earlier = m_job.curD;
        else m_job.later = m_job.curD;
        ++m_job.k;
    } else {
        ++m_job.dir;
        m_job.k = 1;
    }
    if (!this->launchNextTest(pl)) this->finishInput(pl);
}

void Engine::finishInput(PlayLayer* pl) {
    auto& r = m_results[m_job.input];
    r.valid = true;
    r.earlier = m_job.earlier;
    r.later = m_job.later;
    r.total = clearanceTotal(r.earlier, r.later);

    ++m_orderPos;
    if (m_orderPos >= m_order.size()) {
        this->finishAnalysis(pl);
        return;
    }
    if (m_cfg.exactMode) {
        this->startInputTests(pl);
        return;
    }
    int64_t want = branchTickFor(m_order[m_orderPos]);
    if (want - m_snap.tick <= kReuseGap) {
        this->startInputTests(pl); // close enough: reuse the snapshot we already have
        return;
    }
    // Resume the unmodified baseline from the snapshot and run on to the next branch point.
    this->restoreSnapshot(pl);
    m_sched = m_macro.inputs;
    m_cursor = m_snap.cursor;
    m_bs = BS::Advance;
    m_snapTaken = false;
    m_branchTick = want;
}

void Engine::finishAnalysis(PlayLayer* pl) {
    unmuteAudio();
    m_snap = Snapshot{};
    m_phase = Phase::Idle;
    m_hasResults = true;

    int tightest = std::numeric_limits<int>::max();
    size_t tested = 0;
    for (auto const& r : m_results) {
        if (!r.valid) continue;
        ++tested;
        tightest = std::min(tightest, r.total);
    }

    std::string msg = "Analysis done: " + std::to_string(tested) + " inputs, tightest total " +
                      std::to_string(tightest == std::numeric_limits<int>::max() ? 0 : tightest);

    if (m_cfg.exportCsv) {
        try {
            auto stem = std::filesystem::path(m_macro.fileName).stem().string();
            auto path = Mod::get()->getSaveDir() / ("clearance-" + stem + ".csv");
            std::ofstream f(path, std::ios::binary);
            f << resultsToCsv(m_macro, m_results);
            if (f) msg += " (CSV saved)";
        } catch (...) {
        }
    }
    setStatus(msg);
    Notification::create(msg, NotificationIcon::Success)->show();

    if (m_overlay) m_overlay->setListVisible(m_cfg.showList);
    if (m_cfg.autoPlay) m_pendingPlay = true;
    (void)pl;
}

} // namespace cc
