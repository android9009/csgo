#include "skeet/rage/spread.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
using namespace skeet;
using namespace skeet::rage;
struct Random { std::uint32_t value = 0; int calls = 0; };
void seed(void* p, std::int32_t n) { auto& r = *static_cast<Random*>(p); r.value = n; r.calls = 0; }
float uniform(void* p, float lo, float hi) {
    auto& r = *static_cast<Random*>(p); r.value = r.value * 1664525u + 1013904223u; ++r.calls;
    return lo + (hi - lo) * float(r.value >> 8) / 16777216.0f;
}
void pattern(void*, std::uint32_t, std::int32_t, std::int32_t pellet, float& a, float& r) {
    a = float(pellet) * 0.3f; r = 0.1f + float(pellet % 5) * 0.1f;
}
float sine(float x) { return std::sin(x); }
float cosine(float x) { return std::cos(x); }
int main() {
    Random state; SpreadRandom random{&state, seed, uniform}; RageTrigonometry trig{sine, cosine};
    ShotgunPattern pat{nullptr, pattern};
    std::array<SpreadSeed, 256> std_seeds{}, pattern_seeds{};
    fill_spread_plane(std_seeds, false, random, trig); fill_spread_plane(pattern_seeds, true, random, trig);
    auto* standard = std_seeds.data(); auto* patterns = pattern_seeds.data(); SpreadTables tables(standard, patterns);
    SpreadParameters p{25, 0, 0.08f, 0.04f, 1.f, 8, false, 4};
    std::array<RageSpreadSample, 8> pellets, again;
    assert(generate_shotgun_pellets(p, 0, random, pat, trig, pellets)); assert(state.calls == 32);
    const auto first = generate_spread_sample(p, 2, tables, random, pat, trig);
    assert(std::fabs(first.first - pellets[0].first) < 1e-6f);
    assert(std::fabs(first.second - pellets[0].second) < 1e-6f);
    assert(pellets[0].first != pellets[1].first || pellets[0].second != pellets[1].second);
    assert(generate_shotgun_pellets(p, 0, random, pat, trig, again));
    for (int i = 0; i < 8; ++i) { assert(pellets[i].first == again[i].first); assert(pellets[i].second == again[i].second); }
    p.shotgun_patterns = true;
    assert(generate_shotgun_pellets(p, 0, random, pat, trig, pellets)); assert(state.calls == 16);
    const auto mean = generate_spread_sample(p, 2, tables, random, pat, trig);
    float x = 0, y = 0; for (auto pellet : pellets) { x += pellet.first; y += pellet.second; }
    assert(std::fabs(mean.first - x / 8) < 1e-6f && std::fabs(mean.second - y / 8) < 1e-6f);
    assert(!generate_shotgun_pellets(p, 0, random, {}, trig, pellets));
    assert(!generate_shotgun_pellets(p, 128, random, pat, trig, pellets));
    assert(!generate_shotgun_pellets(p, 0, random, pat, trig, std::span(pellets).first(7)));
}
