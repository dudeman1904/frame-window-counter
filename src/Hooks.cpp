#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include "Engine.hpp"

using namespace geode::prelude;

namespace {
// GJBaseGameLayer is also the base of the editor; only act on the real PlayLayer.
PlayLayer* asPlayLayer(GJBaseGameLayer* self) {
    auto pl = PlayLayer::get();
    if (pl && static_cast<GJBaseGameLayer*>(pl) == self) return pl;
    return nullptr;
}
} // namespace

class $modify(ClearanceBaseLayer, GJBaseGameLayer) {
    // Runs once per real frame. While analysing, this steps the simulation many ticks per frame
    // (within a time budget) so the game stays responsive.
    void update(float dt) {
        auto pl = asPlayLayer(this);
        auto& eng = cc::Engine::get();
        if (!pl || !eng.wantsUpdate()) {
            GJBaseGameLayer::update(dt);
            return;
        }
        eng.drive(pl, dt, [this](float d) { GJBaseGameLayer::update(d); });
    }

    // Runs once per physics tick: inject macro inputs before, inspect results after.
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto pl = asPlayLayer(this);
        auto& eng = cc::Engine::get();
        if (!pl || !eng.ticking()) {
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            return;
        }
        eng.onPreTick(pl);
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        eng.onPostTick(pl);
    }

    // Ignore real clicks while the mod is analysing or playing a macro.
    void processQueuedButtons(float dt, bool clearInputQueue) {
        if (asPlayLayer(this) && cc::Engine::get().locksInput()) {
            m_queuedButtons.clear();
            return;
        }
        GJBaseGameLayer::processQueuedButtons(dt, clearInputQueue);
    }
};

class $modify(ClearancePlayLayer, PlayLayer) {
    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        cc::Engine::get().onSetup(this);
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        cc::Engine::get().onReset(this);
    }

    // While analysing, a "death" just ends that test instead of killing the player.
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (cc::Engine::get().onDestroyPlayer(this, object)) return;
        PlayLayer::destroyPlayer(player, object);
    }

    void levelComplete() {
        if (cc::Engine::get().onLevelEnd(this)) return;
        PlayLayer::levelComplete();
    }

    void playEndAnimationToPos(CCPoint position) {
        if (cc::Engine::get().onLevelEnd(this)) return;
        PlayLayer::playEndAnimationToPos(position);
    }

    void pauseGame(bool unfocused) {
        cc::Engine::get().onPause(this, unfocused);
        PlayLayer::pauseGame(unfocused);
    }

    void onQuit() {
        cc::Engine::get().onQuit(this);
        PlayLayer::onQuit();
    }
};
