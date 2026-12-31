#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

using namespace geode::prelude;

// How it works: when the jump button is released before the tap did anything, the release is
// held back. It is sent as soon as the tap is used (jump or orb) or the buffer time runs out.
namespace {

constexpr int JUMP = 1;

struct Tap {
    int age = 0;            // physics steps since the press
    bool down = false;      // the game thinks the button is held
    bool pending = false;   // the finger is up, the release is still held back
    bool used[2] = {};      // per player: the tap has done something
} g_taps[2];                // by the isPlayer1 flag of the input

bool g_sending = false; // a held back release is being sent
bool g_safe = false;    // the buffer changed a click in this attempt

bool enabledFor(PlayerObject* p) {
    char const* key = p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball"
                    : p->m_isDart ? "wave" : p->m_isRobot ? "robot" : p->m_isSpider ? "spider"
                    : p->m_isSwing ? "swing" : "cube";
    return Mod::get()->getSettingValue<bool>(key);
}

// UFO and swing act on the press itself, so holding longer is harmless and only an orb counts.
// Ship and wave are steered by holding, there too only an orb ends the wait early.
bool jumpCounts(PlayerObject* p) {
    return !(p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing);
}

// the players a button controls
std::array<PlayerObject*, 2> targets(GJBaseGameLayer* layer, bool isPlayer1) {
    bool dual = layer->m_gameState.m_isDualMode;
    bool separate = layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode;
    if (dual && !separate) return {layer->m_player1, layer->m_player2};
    if (dual && !isPlayer1) return {layer->m_player2, nullptr};
    return {layer->m_player1, nullptr};
}

// should the release still wait?
bool waiting(GJBaseGameLayer* layer, bool isPlayer1) {
    auto const& tap = g_taps[isPlayer1];
    int length = static_cast<int>(Mod::get()->getSettingValue<int64_t>("buffer-ms")) * 240 / 1000;
    if (tap.age >= length) return false;
    for (auto p : targets(layer, isPlayer1)) {
        if (!p || p->m_isDead || !enabledFor(p)) continue;
        // a dash orb lasts as long as the button is held
        if (!tap.used[p == layer->m_player2] || p->m_isDashing) return true;
    }
    return false;
}

void sendRelease(GJBaseGameLayer* layer, bool isPlayer1) {
    auto& tap = g_taps[isPlayer1];
    tap.pending = false;
    tap.down = false;
    g_sending = true;
    layer->handleButton(false, JUMP, isPlayer1);
    g_sending = false;
}

void markUsed(PlayerObject* player) {
    auto pl = PlayLayer::get();
    if (!pl || (player != pl->m_player1 && player != pl->m_player2)) return;
    bool second = player == pl->m_player2;
    bool separate = pl->m_levelSettings && pl->m_levelSettings->m_twoPlayerMode;
    if (separate) g_taps[!second].used[second] = true;
    else g_taps[0].used[second] = g_taps[1].used[second] = true;
}

}

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        bool ours = button == JUMP && !g_sending && static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;
        if (!ours) return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        auto& tap = g_taps[isPlayer1];
        if (down) {
            if (tap.pending) sendRelease(this, isPlayer1); // a new tap replaces the buffered one
            tap = {};
            tap.down = true;
        } else if (tap.down && waiting(this, isPlayer1)) {
            tap.pending = true;
            g_safe = true;
            return;
        } else {
            tap.down = false;
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
        if (isHalfTick || static_cast<GJBaseGameLayer*>(PlayLayer::get()) != this) return;
        for (bool isPlayer1 : {false, true}) {
            auto& tap = g_taps[isPlayer1];
            if (!tap.down) continue;
            ++tap.age;
            if (tap.pending && !waiting(this, isPlayer1)) sendRelease(this, isPlayer1);
        }
    }
};

class $modify(PlayerObject) {
    void incrementJumps() {
        PlayerObject::incrementJumps();
        if (jumpCounts(this)) markUsed(this);
    }

    void ringJump(RingObject* object, bool skipCheck) {
        bool ready = m_stateRingJump;
        PlayerObject::ringJump(object, skipCheck);
        if (ready && !m_stateRingJump) markUsed(this);
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        g_taps[0] = g_taps[1] = {};
        g_safe = false;
        return PlayLayer::init(level, useReplay, dontCreateObjects);
    }

    void resetLevel() {
        for (bool isPlayer1 : {false, true})
            if (g_taps[isPlayer1].pending) sendRelease(this, isPlayer1);
        bool test = m_isTestMode;
        if (g_safe && Mod::get()->getSettingValue<bool>("safe-mode")) m_isTestMode = true;
        PlayLayer::resetLevel();
        m_isTestMode = test;
        g_safe = false;
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool test = m_isTestMode;
        if (g_safe && Mod::get()->getSettingValue<bool>("safe-mode")) m_isTestMode = true;
        PlayLayer::destroyPlayer(player, object);
        m_isTestMode = test;
    }

    void levelComplete() {
        bool test = m_isTestMode;
        if (g_safe && Mod::get()->getSettingValue<bool>("safe-mode")) m_isTestMode = true;
        PlayLayer::levelComplete();
        m_isTestMode = test;
    }

    void onQuit() {
        bool test = m_isTestMode;
        if (g_safe && Mod::get()->getSettingValue<bool>("safe-mode")) m_isTestMode = true;
        g_taps[0] = g_taps[1] = {};
        PlayLayer::onQuit();
        m_isTestMode = test;
    }
};
