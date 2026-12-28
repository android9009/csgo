#include <doctest/doctest.h>

#include "MenuGate.h"

using nl::menu::Eligible;
using nl::menu::Gate;
using nl::menu::Sample;
using nl::menu::SameTarget;

namespace {

// A settled main-menu reading: everything green, menu state up, panel present.
Sample MenuSample() {
    Sample sample;
    sample.processAlive = true;
    sample.imageVerified = true;
    sample.requiredModules = true;
    sample.visibleWindow = true;
    sample.signonRead = true;
    sample.signon = 0;
    sample.processAgeMs = nl::menu::kProcessAgeMs;
    sample.mainMenuState = true;
    sample.panel = 0x1000;
    return sample;
}

// Already in a match: no menu at all, signon FULL.
Sample GameSample() {
    Sample sample = MenuSample();
    sample.signon = 6;
    sample.mainMenuState = false;
    sample.panel = 0;
    return sample;
}

} // namespace

TEST_CASE("the gate needs the same menu state for five seconds") {
    Gate gate;
    const Sample sample = MenuSample();
    CHECK_FALSE(gate.Update(sample, 100));
    CHECK_FALSE(gate.Update(sample, 5099));
    CHECK(gate.Update(sample, 5100));
}

TEST_CASE("leaving the menu restarts the countdown") {
    Gate gate;
    Sample sample = MenuSample();
    REQUIRE_FALSE(gate.Update(sample, 100));

    sample.mainMenuState = false;
    CHECK_FALSE(gate.Update(sample, 5200));
    sample.mainMenuState = true;
    CHECK_FALSE(gate.Update(sample, 5300)); // fresh countdown from here
    CHECK_FALSE(gate.Update(sample, 10000));
    CHECK(gate.Update(sample, 10300));
}

TEST_CASE("switching panorama panels restarts the countdown") {
    Gate gate;
    Sample sample = MenuSample();
    REQUIRE_FALSE(gate.Update(sample, 100));

    sample.panel = 0x2000;
    CHECK_FALSE(gate.Update(sample, 15500));
    CHECK(gate.Update(sample, 20500));
}

TEST_CASE("a fully connected game is eligible without a menu") {
    Gate gate;
    const Sample game = GameSample();
    CHECK(Eligible(game));
    CHECK_FALSE(gate.Update(game, 30000));
    CHECK_FALSE(gate.Update(game, 34999));
    CHECK(gate.Update(game, 35000));
    CHECK(SameTarget(game, game));
}

TEST_CASE("connection states in between are never eligible") {
    Sample connecting = GameSample();
    connecting.signon = 5;
    CHECK_FALSE(Eligible(connecting));

    Gate gate;
    const Sample game = GameSample();
    REQUIRE_FALSE(gate.Update(game, 30000));
    CHECK_FALSE(gate.Update(connecting, 35100));
    CHECK_FALSE(gate.Update(game, 35200)); // restarted
    CHECK(gate.Update(game, 40200));
}

TEST_CASE("a live game and a menu are different targets") {
    const Sample game = GameSample();
    const Sample menu = MenuSample();
    CHECK_FALSE(SameTarget(game, menu));

    Gate gate;
    REQUIRE_FALSE(gate.Update(menu, 40300));
    CHECK(gate.Update(menu, 45300));
}

TEST_CASE("every precondition can hold the gate closed") {
    Sample sample = MenuSample();
    sample.processAgeMs = nl::menu::kProcessAgeMs - 1;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.imageVerified = false;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.visibleWindow = false;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.requiredModules = false;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.signonRead = false;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.processAlive = false;
    CHECK_FALSE(Eligible(sample));

    sample = MenuSample();
    sample.panel = 0;
    CHECK_FALSE(Eligible(sample));
}

TEST_CASE("the settled fallback does not need the menu panel") {
    Sample sample = MenuSample();
    sample.mainMenuState = false;
    sample.panel = 0;
    CHECK_FALSE(Eligible(sample));       // strict path stays closed
    CHECK(nl::menu::RelaxedEligible(sample));

    sample.signon = 6;
    CHECK(nl::menu::RelaxedEligible(sample));

    // A client that is mid-connection must never pass the fallback.
    for (int signon : {1, 2, 3, 4, 5}) {
        sample.signon = signon;
        CHECK_FALSE(nl::menu::RelaxedEligible(sample));
    }

    sample.signon = 0;
    sample.processAgeMs = 1000;
    CHECK_FALSE(nl::menu::RelaxedEligible(sample));

    sample = MenuSample();
    sample.visibleWindow = false;
    CHECK_FALSE(nl::menu::RelaxedEligible(sample));
}

TEST_CASE("the pending reason names what the gate is waiting for") {
    Sample sample;
    CHECK(std::string(nl::menu::PendingReason(sample)).find("not running") != std::string::npos);

    sample = MenuSample();
    sample.mainMenuState = false;
    CHECK(std::string(nl::menu::PendingReason(sample)).find("main menu") != std::string::npos);

    sample = MenuSample();
    sample.signon = 6;
    CHECK(std::string(nl::menu::PendingReason(sample)).find("connected") != std::string::npos);
}
