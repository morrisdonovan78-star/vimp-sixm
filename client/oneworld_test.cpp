// oneworld_test: one world for everyone (oneworld.h) and the check of hooked functions (headcheck.h), no game.
#include "footprint.h"
#include "standmath.h"
#include "firemath.h"
#include "cuemath.h"
#include "workoutmath.h"
#include "loosemath.h"
#include "oneworld.h"
#include "vehstate.h"
#include <cstring>
#include "headcheck.h"
#include "ride.h"

#include <chrono>
#include <cstdio>
#include <unordered_map>
#include <vector>

static int g_failed = 0;
static void check(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
    if (!ok) ++g_failed;
}

struct P { float pos[3]; };
struct Car { int owner; float pos[3]; bool claimed; };

// n games fill the same `spaces`; each shares what it made, then every game applies the rule until nothing changes.
// Returns how many spaces do not have exactly one car.
static int meet(int n, int spaces, bool sameMoment) {
    std::vector<Car> cars;
    for (int g = 1; g <= n; ++g)
        for (int s = 0; s < spaces; ++s)
            cars.push_back({g, {s * 2.4f + g * 0.003f, 0, 0}, sameMoment || g == (s % n) + 1});  // else: one was first
    for (bool changed = true; changed;) {
        changed = false;
        for (size_t i = 0; i < cars.size(); ++i)
            for (const Car& o : cars)
                if (o.claimed && o.owner != cars[i].owner && oneworld::samePlace(cars[i].pos, o.pos, oneworld::kSameCarM) &&
                    oneworld::theirsStays(cars[i].claimed, cars[i].owner, o.owner)) {
                    cars.erase(cars.begin() + static_cast<long long>(i--));
                    changed = true;
                    break;
                }
    }
    int wrong = 0;
    for (int s = 0; s < spaces; ++s) {
        int here = 0;
        for (const Car& c : cars) here += std::fabs(c.pos[0] - s * 2.4f) < 1.0f;
        wrong += here != 1;
    }
    return wrong;
}

int main() {
    using namespace oneworld;
    check(meet(2, 40, true) == 0, "two players, every space shared at the same moment: one car in each");
    check(meet(2, 40, false) == 0, "two players, one was first in each space: one car in each");
    check(meet(100, 12, true) == 0 && meet(100, 12, false) == 0, "100 players: one car in each space");
    const float a[3] = {0, 0, 0}, beside[3] = {2.4f, 0, 0}, above[3] = {0, 0, 3.2f}, on[3] = {0.5f, 0.4f, 0.3f};
    check(!samePlace(a, beside, kSameCarM), "the car in the next space is another car");
    check(!samePlace(a, above, kSameCarM), "the car on the next floor is another car");
    check(samePlace(a, on, kSameCarM), "a car half a metre off is the same space");

    {
        using footprint::Body;
        auto body = [](float x, float y, float h, float len, float wide, float tall, float z = 0, float off = 0) {
            Body b;
            b.pos[0] = x, b.pos[1] = y, b.pos[2] = z, b.heading = h;
            b.size = {{-wide / 2, -len / 2 + off, 0}, {wide / 2, len / 2 + off, tall}, true};
            return b;
        };
        auto same = [](const Body& p, const Body& q) { return footprint::sameSpot(p, q) && footprint::sameSpot(q, p); };
        auto apart = [](const Body& p, const Body& q) { return !footprint::sameSpot(p, q) && !footprint::sameSpot(q, p); };
        const Body car = body(0, 0, 0.7f, 5, 2, 1.7f), trailer = body(0, 0, 0, 16, 2.6f, 4), cab = body(0, 4, 0, 7, 2.5f, 3.5f);
        check(std::fabs(footprint::area(footprint::corners(car)) - 10) < 0.01f, "a car's ground");
        check(std::fabs(footprint::shared(footprint::corners(car), footprint::corners(car)) - 10) < 0.01f, "all of it lies within itself");
        check(same(trailer, cab), "a lorry where the other game has a trailer: one spot, centres 4 m apart");
        check(apart(trailer, body(0, 9.2f, 0, 7, 2.5f, 3.5f)), "the lorry that pulls the trailer is another place");
        check(apart(car, body(2.2f * std::cos(0.7f), 2.2f * std::sin(0.7f), 0.7f, 5, 2, 1.7f)), "door to door: two places");
        check(apart(body(0, 0, 0, 5, 2, 1.7f), body(0, 4.6f, 0, 5, 2, 1.7f)), "nose to tail after a knock: two places");
        check(apart(body(0, 0, 0, 5, 2, 1.7f), body(0, 0, 0, 5, 2, 1.7f, 3.0f)), "the next floor: two places");
        const Body jet = body(0, 0, 0, 60, 55, 16), small = body(1, 12, 0.1f, 32, 30, 9);
        check(same(jet, small), "an airliner and a small jet on one stand: one spot");
        check(apart(jet, body(50, 0, 0, 60, 55, 16)), "the airliner on the next stand, wing under wing: two places");
        check(apart(jet, body(0, 28, 0, 5, 2.5f, 2)), "the tug under its nose is not on its spot");
        check(apart(jet, body(15, 0, 0, 16, 2.6f, 4)), "a tanker under its wing is not either");
        check(same(body(0, 0, 0, 16, 2.6f, 4, 0, -6), body(0, -12, 3.1415927f, 16, 2.6f, 4, 0, -6)), "turned about, its origin at one end");
        Body unknown = car;
        unknown.size.known = false;
        check(apart(car, unknown), "a model the game does not have yet: the centres decide");
    }

    {
        using namespace cuemath;
        check(stageOf(true, true, kCue, 0, NONE) == LEANS && stageOf(true, true, kCue, kReady, LEANS) == LEANS, "a pool shot: aiming at the table leans");
        check(stageOf(true, true, kCue, kStrikes, NONE) == LEANS && stageOf(true, true, kCue, kStrikes, LEANS) == LEANS, "the last shot's strike is not this one's");
        check(stageOf(true, true, kCue, kDraws, LEANS) == DRAWS && stageOf(true, true, kCue, kStrikes, DRAWS) == STRIKES &&
                  stageOf(true, true, kCue, kStrikes, STRIKES) == STRIKES && stageOf(true, true, kCue, kReady, DRAWS) == LEANS, "a pool shot: its stages");
        check(stageOf(false, true, kCue, kDraws, LEANS) == NONE && stageOf(true, false, kCue, kDraws, LEANS) == NONE && stageOf(true, true, 1, kDraws, LEANS) == NONE,
              "a cue pointed at somebody, or another weapon, is not a pool shot");
        Stage s;
        float d;
        check(read(write(DRAWS, 0.112f), s, d) && s == DRAWS && std::fabs(d - 0.112f) < 0.001f, "a drawn cue, written and read");
        check(read(write(NONE, 0.3f), s, d) && s == NONE && d == 0 && write(NONE, 0.3f).size() == 1, "no shot, written and read");
        check(!read({}, s, d) && !read({9, 0, 0}, s, d) && !read({2, 0}, s, d), "a broken shot is not read");
        Draw w;
        check(w.step(LEANS, 0.716f) == 0 && std::fabs(w.step(DRAWS, 0.605f) - 0.111f) < 0.001f, "the cue is drawn by what it slid");
        check(w.step(NONE, 0) == 0 && w.step(DRAWS, 0.6f) == 0 && std::fabs(w.step(DRAWS, 0.5f) - 0.1f) < 0.001f, "a new shot starts where the cue lies");
        const loosemath::V ax = loosemath::turn(loosemath::fromEuler({0, 0, 1.5707963f}), {1, 0, 0});
        check(std::fabs(ax.x) < 0.001f && std::fabs(ax.y - 1) < 0.001f, "which way a turned thing's axis points");
        Sent t;
        check(!t.due(NONE, 0, 5) && t.due(LEANS, 0, 5), "said when it starts, not before");
        t = {DRAWS, 0.1f, 1000};
        check(!t.due(DRAWS, 0.2f, 1040) && t.due(DRAWS, 0.2f, 1050) && !t.due(DRAWS, 0.101f, 2000) && t.due(STRIKES, 0.1f, 1001), "said 20 times a second at most, a strike at once");
        Arm a;
        for (int i = 0; i < 30; ++i) a.step(DRAWS, 0.2f, 0.033f);
        check(std::fabs(a.at - 0.2f) < 0.001f, "the copy's arm draws back");
        for (int i = 0; i < 3; ++i) a.step(STRIKES, 0.2f, 0.033f);
        check(std::fabs(a.at - kFollowM) < 0.001f, "and strikes in a tenth of a second");
    }
    {
        using namespace workoutmath;
        const Kind &bench = *kind(1), &pull = *kind(2), &dips = *kind(3);
        const auto near_ = [](float a, float b, float d) { return std::fabs(a - b) <= d; };
        check(!kind(0) && !kind(4) && bench.clips[0].part == WORK && pull.clips[0].part == WORK && dips.clips[0].part == WORK, "three machines, the lifting clip first");
        check(near_(phaseOf(pull, 0.563f), 0.2f, 0.03f) && phaseOf(pull, 0.183f) == 1 && phaseOf(pull, 0.6f) == 0 && near_(phaseOf(pull, 0.373f), 0.6f, 0.01f), "a pull-up: up as the arms bend");
        check(near_(phaseOf(bench, 0.572f), 0.88f, 0.03f) && phaseOf(bench, 0.29f) == 0 && near_(phaseOf(bench, 0.369f), 0.3f, 0.02f), "a bench press: up as the arms stretch");
        check(near_(bodyAt(pull, 0.6f), 0.64f, 0.001f) && near_(bodyAt(pull, 1), 0.90f, 0.001f) && near_(bodyAt(pull, 0), 0.31f, 0.001f), "where the hips are on the bar");
        const Body up{0.55f, 0.99f, -0.13f, 0.05f}, hang{0.563f, 0.766f, 1.02f, 0.08f}, top{0.183f, 0.877f, 0.46f, 0.65f}, bars{0.31f, 0.98f, 0.16f, 0.05f};
        check(stands(up) && !stands(hang) && !stands(bars), "who stands and who trains");
        Own o;
        check(o.step(0, -1, 0, up, 0).kind == 0, "nothing while he stands");
        check(o.step(2, 6, 0.1f, up, 100).kind == 0, "an end alone begins nothing");
        Shown s = o.step(2, 1, 0.5f, up, 200);
        check(s.kind == 2 && s.clip == 1 && s.phase == 0.5f, "he jumps up to the bar");
        s = o.step(2, -1, 0, hang, 1000);
        check(s.kind == 2 && s.clip == kWork && s.phase < 0.25f && near_(s.lift, -0.3f, 0.06f), "he hangs on it, lower than the clip");
        s = o.step(2, -1, 0, top, 2000);
        check(s.phase == 1 && near_(s.lift, -0.25f, 0.03f), "his chin over it");
        s = o.step(2, 6, 0.3f, hang, 3000);
        check(s.clip == 6 && o.leaving, "he lets go");
        check(o.step(2, -1, 0, up, 3100).kind == 2 && o.step(2, -1, 0, up, 3400).kind == 0, "and is done");
        o.step(3, 1, 0.78f, bars, 5000);
        s = o.step(3, -1, 0, bars, 5200);
        check(s.kind == 3 && s.clip == 1 && s.phase == 1 && o.step(3, -1, 0, bars, 9000).kind == 3, "hands on the dip bars, however long");
        o.step(3, -1, 0, up, 9100);
        check(o.at.kind == 3 && o.step(3, -1, 0, up, 10400).kind == 0, "walked off without an end: done after a second");
        Shown r;
        check(read(write({2, 0, 0.42f, -0.24f}), r) && r.kind == 2 && r.clip == 0 && near_(r.phase, 0.42f, 0.003f) && near_(r.lift, -0.24f, 0.001f), "written and read");
        check(read(write({}), r) && r.kind == 0 && write({}).size() == 1, "no training, written and read");
        check(!read({}, r) && !read({4, 0, 0, 0}, r) && !read({1, 12, 0, 0}, r) && !read({1, 0, 9}, r), "a broken one is not read");
        check(barInHands(1, kWork) && barInHands(1, 3) && !barInHands(1, 1) && !barInHands(1, 7) && !barInHands(2, kWork), "when the bar is in his hands");
        Sent t;
        check(!t.due({}, 9) && t.due({1, 1, 0, 0}, 9), "said when it begins");
        t = {{1, 0, 0.5f, 0}, 1000};
        check(!t.due({1, 0, 0.6f, 0}, 1040) && t.due({1, 0, 0.6f, 0}, 1050) && !t.due({1, 0, 0.502f, 0}, 5000) && t.due({}, 1001), "20 times a second at most, the end at once");
        for (float real : {0.83f, 3.4f}) {  // the copy catches up and does not swing about it, whatever the clip's length
            float at = 0, most = 0, rate = 0;
            for (int i = 0; i < 14; ++i) rate = rateTo(0.8f, at, real < 1 ? 0.83f : 1.5f, rate), at += rate * 0.09f / real, most = std::fmax(most, at);
            check(near_(at, 0.8f, 0.03f) && most < 0.82f, "the copy gets where its player is");
            check(rateTo(0.8f, 0.75f, 0.83f, 0) == 0 && rateTo(0.8f, 0.75f, 0.83f, 1) > 0 && rateTo(0.8f, 0.70f, 0.83f, 0) > 0, "and lies still there");
        }
    }
    {
        using namespace firemath;
        std::vector<firemath::P> f{{-3342.0f, 10.0f, 5.0f}, {-3339.5f, 12.25f, 5.5f}}, g;
        check(firemath::read(firemath::write(f), g) && g.size() == 2 && dist(g[1], f[1]) < 0.05f, "fires, written and read");
        check(firemath::read(firemath::write({}), g) && g.empty(), "no fires");
        check(!firemath::read({2, 0, 0}, g), "half a list is not read");
        Books a;
        a.look({{1, f[0]}}, {}, 1000);
        check(a.ours(1100).empty(), "a flash is not told");
        a.look({{1, f[0]}}, {}, 1500);
        check(a.ours(1500).size() == 1, "our fire is told");
        // the other game: misses it, lights it (a script's), never tells it as its own, nor what spreads from it
        Books m;  // a friend's molotov shown here burns before they tell of the fire
        m.look({{3, f[0]}}, {}, 1000, {f[0]});
        m.look({{3, f[0]}}, {}, 1900, {f[0]});
        check(m.ours(1900).empty(), "a friend's explosion's fire is not ours");
        Books b;
        b.look({}, {f[0]}, 1000);
        check(b.missing({f[0]}).size() == 1, "theirs is missing here");
        b.look({{7, f[0]}}, {f[0]}, 1200);
        check(b.missing({f[0]}).empty() && b.ours(3000).empty(), "lit here, and not ours");
        check(b.missing({{f[0].x, f[0].y, f[0].z - 1.4f}}).empty(), "the game put it on the ground, higher than asked");
        firemath::P spread{f[0].x + 2.0f, f[0].y, f[0].z};
        b.look({{7, f[0]}, {8, spread}}, {f[0]}, 2000);
        check(b.ours(5000).empty(), "what spreads from theirs is theirs");
        b.look({{7, f[0]}, {8, spread}}, {}, 2500);
        check(b.over(3000).empty() && b.over(4000).size() == 2, "out when they say so, after a moment");
        firemath::P far{f[0].x + 30.0f, f[0].y, f[0].z};
        b.look({{9, far}}, {f[0]}, 5000);
        check(b.ours(6000).size() == 1, "our own fire beside theirs is told");
    }
    {
        using namespace standmath;
        Node n, m;
        n.net = 407, n.t = 0xFFFFFFF0u, n.at.off[0] = -1.25f, n.at.off[1] = -31.5f, n.at.off[2] = 2.7f, n.at.heading = -0.5f;
        check(read(write(n), m) && m.net == 407 && m.t == n.t && !changed(n.at, m.at), "a place on a vehicle, written and read");
        check(write(Node{}).size() == 2 && read(write(Node{}), m) && !m.net, "off it");
        check(!read({1}, m) && !read({1, 0, 3}, m), "half a message is not read");
        Track t;
        Place a, b;
        b.off[1] = 1.0f, b.heading = 6.2f;
        float v[3];
        Place o;
        check(!t.sample(5, o, v), "nothing known yet");
        t.add(0xFFFFFF00u, a);
        t.add(0xFFFFFF00u + 5000u, b);  // over the clock's end, after 5 s without news
        check(t.sample(0xFFFFFF00u + 3000u, o, v) && o.off[1] == 0 && v[1] == 0, "it stood still until just before it moved");
        check(t.sample(0xFFFFFF00u + 4950u, o, v) && std::fabs(o.off[1] - 0.5f) < 0.01f && std::fabs(v[1] - 10.0f) < 0.1f &&
                  std::fabs(std::remainder(o.heading, 6.2831853f)) < 0.06f,
              "between two places, turning the short way");
        check(t.sample(0xFFFFFF00u + 9000u, o, v) && o.off[1] == 1.0f && v[1] == 0, "after the last: there it stands");
    }

    std::vector<P> none, one{{{10, 0, 0}}}, far{{{400, 0, 0}}}, crowd(99, P{{5, 5, 0}});
    check(makeShare(a, none) == 1.0f && makeShare(a, far) == 1.0f, "alone, or the others far off: the usual number");
    check(std::fabs(makeShare(a, one) - 0.5f) < 1e-6f, "two together: half each");
    check(std::fabs(makeShare(a, crowd) - 0.01f) < 1e-6f, "a hundred together: a hundredth each");
    std::vector<P> mid{{{180, 0, 0}}};
    check(makeShare(a, mid) > 0.6f && makeShare(a, mid) < 0.7f, "between near and far: in between");

    {
        Stuck s;
        check(!s.step(0.3f, 6, 1000) && !s.step(4, 30, 1100), "a car that follows, or trails a little at speed, is not stuck");
        check(!s.step(4, 6, 2000) && !s.step(5, 6, 2200) && s.step(5, 6, 2400), "0.35 s far behind: stuck");
        check(!s.step(0.2f, 6, 2500) && !s.step(4, 6, 2600), "put in place: counted anew");
        uint8_t a[vehstate::kParts] = {1, 0, 2, 0, 200, 250}, b[vehstate::kParts] = {0, 1, 0, 4, 240, 90};
        check(vehstate::isWorse(b, a) && vehstate::isWorse(a, b), "each has damage the other lacks");
        // The game's own scale, as measured: engine reads (set - 0.8) / 0.2, body 0.2 + 0.8 * set.
        auto reads = [](float v) { return vehstate::health(v); };
        bool same = true, alive = true;
        for (int y = 0; y <= 250; ++y) {
            const float e = vehstate::engineToSet(static_cast<uint8_t>(y)), b1 = vehstate::bodyToSet(static_cast<uint8_t>(y));
            alive = alive && e >= 0.8f && e <= 1.f;
            same = same && std::abs(reads((e - 0.8f) / 0.2f) - y) <= 1 && (y < 50 || std::abs(reads(0.2f + 0.8f * b1) - y) <= 1);
        }
        check(alive, "no engine health of a living car kills its copy");
        check(same, "a copy reads the health its owner's car reads");
        uint8_t bike = 0, car = 0, handed = 0;
        check(!vehstate::windowsGone(0x3F, bike, 0) && !vehstate::windowsGone(0x30, car, 0), "windows a model never had are not gone");
        check(vehstate::windowsGone(0x31, car, 0) == 0x01, "one seen whole, then not: gone");
        const uint8_t asNew[6] = {0, 0, 0, 0, 250, 250}, hurt[6] = {0, 1, 2, 0, 150, 175}, close[6] = {0, 1, 2, 0, 130, 170};
        check(vehstate::looksOther(asNew, hurt) && vehstate::looksOther(hurt, asNew), "a whole copy of a broken car is put right, and the other way round");
        check(!vehstate::looksOther(hurt, close) && !vehstate::looksOther(asNew, asNew), "a few hundredths of health are not");
        const uint8_t owner[6] = {0, 3, 0, 0, 150, 240}, base[6] = {3, 3, 0, 5, 112, 240}, shot[6] = {3, 3, 1, 13, 100, 200};
        uint8_t got[6];
        vehstate::sinceBase(base, base, owner, got);
        check(!vehstate::isWorse(got, owner) && !vehstate::looksOther(got, owner), "a copy nothing happened to is its owner's car");
        vehstate::sinceBase(shot, base, owner, got);
        check(got[1] == 3 && got[2] == 1 && got[3] == 8 && got[4] == 138 && got[5] == 200, "only what was done to it since is told");
        const uint8_t none[6] = {0, 0, 0, 0, 250, 250};
        vehstate::sinceBase(none, none, owner, got);
        check(got[1] == 3 && got[3] == 0, "a part that would not come off is not said to be back on");
        check(vehstate::windowsGone(0x30, car, 0x01) == 0, "whole again after a repair");
        check(vehstate::windowsGone(0x33, handed, 0x03) == 0x03, "handed to us without two of them: they stay gone");
        uint8_t x[vehstate::kParts], y[vehstate::kParts];
        std::memcpy(x, a, sizeof x), std::memcpy(y, b, sizeof y);
        vehstate::addWorse(x, b), vehstate::addWorse(y, a);
        check(!vehstate::isWorse(x, y) && !vehstate::isWorse(y, x) && x[4] == 200 && x[5] == 90 && x[1] == 1 && x[2] == 2 && x[3] == 4,
              "told to each other, both cars are damaged the same");
        const uint8_t open[vehstate::kParts] = {63, 0, 0, 0, 250, 246}, whole[vehstate::kParts] = {0, 0, 0, 0, 250, 250};
        check(!vehstate::isWorse(open, whole), "open doors and a point of health are no damage");
    }
    const float edge[3] = {120, 0, 0};
    std::vector<P> beside1{{{5, 0, 0}}}, there{{{130, 20, 0}}};
    check(!leftBehind(edge, a, beside1), "at the edge of two players side by side: nobody's to hand over");
    {
        struct P { float pos[3]; };
        const float us[3] = {0, 0, 0}, near[3] = {15, 0, 0}, off[3] = {60, 0, 0};
        const std::vector<P> alone, friendNear{{{0, 5, 0}}}, friendFar{{{300, 0, 0}}};
        check(!unseen(off, us, alone, true), "one handed to us stays while it is on our screen");
        check(!unseen(near, us, alone, false), "and behind our back while it is near");
        check(unseen(off, us, alone, false), "out of everyone's sight it may go");
        check(!unseen(off, us, friendNear, false), "but not while a friend may be looking at it");
        check(unseen(off, us, friendFar, false), "a friend far away does not keep it");
    }
    check(leftBehind(edge, a, there), "far from us and near another player: theirs now");
    check(!leftBehind(a, there[0].pos, there), "and it never comes straight back");
    check(kindNow(kParked, true, 0, 0) == kDriven, "a driver got in: driven");
    check(kindNow(kParked, false, 5.0f, 0) == kDriven, "it moves, whoever drives: driven");
    check(kindNow(kDriven, false, 0, 3000) == kDriven && kindNow(kDriven, false, 0, 11000) == kParked, "left standing: parked after 10 s");
    check(kindNow(kParked, false, 0.1f, 0) == kParked, "a parked car that settles stays parked");

    const float v[3] = {20, 0, 0}, slow[3] = {2, 0, 0}, ahead[3] = {30, 3, 0}, behind[3] = {-30, 0, 0}, off[3] = {120, 0, 0}, side[3] = {5, 30, 0};
    check(popsInFront(a, v, ahead), "30 m ahead at 20 m/s: held back");
    check(!popsInFront(a, v, behind) && !popsInFront(a, v, off) && !popsInFront(a, v, side), "behind, far ahead or beside: made");
    check(!popsInFront(a, slow, ahead), "on foot or slow: made");

    // Dec 22, both players' logs: the lock the clothes need, hooked by the layer.
    const uint8_t dump[16] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x8B, 0x69, 0x1C, 0x48};
    uint8_t now[16] = {0xE9, 0x1B, 0xBE, 0xF9, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0x8B, 0x69, 0x1C, 0x48};
    check(headcheck::hooked(now, dump), "head: larp's jump over the lock is known");
    check(!headcheck::hooked(dump, dump), "head: the untouched function is not a hooked one");
    now[13] = 0x6A;
    check(!headcheck::hooked(now, dump), "head: another function behind a jump is refused");
    now[13] = 0x69, now[7] = 0x12;
    check(!headcheck::hooked(now, dump), "head: something else after the jump is refused");
    // Dec 22, riding with godbl: turning at 1.4 rad/s, our game at 20 frames a second, a pose every 50 ms.
    {
        ride::Angles s;
        float worst = 0, oldWorst = 0, prev = 0, old = 0, oldPrev = 0;
        const float rate = 1.4f, dt = 0.05f;
        for (int f = 0; f < 200; ++f) {
            const float noise = (f * 7 % 5 - 2) * 0.004f;  // poses a little late or early
            const float want[3] = {0.05f, 0, rate * dt * f + noise};
            ride::step(s, want, rate, dt);
            float w = std::remainder(want[2] - old, 6.2831853f);
            if (std::fabs(w) > 2.0f / 57.29578f) old = want[2];  // as it was: only past 2 degrees
            if (f > 20) {
                worst = std::max(worst, std::fabs(std::remainder(s.a[2] - prev, 6.2831853f) - rate * dt));
                oldWorst = std::max(oldWorst, std::fabs(std::remainder(old - oldPrev, 6.2831853f) - rate * dt));
            }
            prev = s.a[2], oldPrev = old;
        }
        std::printf("       a bend: uneven by %.2f degrees a frame at most (was %.2f)\n", worst * 57.29578f, oldWorst * 57.29578f);
        check(worst < oldWorst * 0.6f && worst < 0.012f, "riding: the view turns evenly through a bend");
        const float slope[3] = {0.039f, 0, 0}, slope2[3] = {0.041f, 0, 0};
        ride::Angles r;
        ride::step(r, slope, 0, dt);
        const float before = r.a[0];
        ride::step(r, slope2, 0, dt);
        check(std::fabs(r.a[0] - before) < 0.002f, "riding: no nod where a slope passes 0.04 rad");
        const float turned[3] = {0, 0, 3.0f};
        ride::step(r, turned, 0, dt);
        check(std::fabs(r.a[2] - 3.0f) < 1e-3f, "riding: a car put somewhere else is followed at once");
    }
    {  // loose objects: another one in the memory of one that is gone, and finding the one another game means
        using namespace loosemath;
        check(anotherOne({-465.0f, 1253.9f, 1.9f}, {-481.0f, 1200.8f, 2.1f}, 200), "loose: 55 m in a fifth of a second is another object");
        check(!anotherOne({0, 0, 0}, {8.0f, 0, 1.0f}, 200), "loose: a cone a fast car sends off is the same cone");
        check(anotherOne({0, 0, 0}, {30.0f, 0, 1.0f}, 1000), "loose: 30 m off after a hitch of a second is another one: the game stood still too");
        check(lyingThere(5.0f, 0.0f), "loose: 5 m off and lying still is another one");
        check(!lyingThere(5.0f, 12.0f) && !lyingThere(0.3f, 0.0f), "loose: one that flies, and one nudged, is the same");
        struct Old {
            uint32_t model;
            V home;
        };
        std::unordered_map<uintptr_t, Old> objs;
        Index ix;
        for (uintptr_t i = 1; i <= 900; ++i) {
            const Old o{static_cast<uint32_t>(i % 60), {static_cast<float>(i % 31) * 3, static_cast<float>(i / 31) * 3, 0}};
            objs.emplace(i * 4096, o);
            ix.add(o.model, o.home, i * 4096);
        }
        std::vector<Old> want;  // 600 of another game: every third is here (a hand's width off), the rest are not
        for (int i = 0; i < 600; ++i) {
            const auto& o = objs[static_cast<uintptr_t>(i % 900 + 1) * 4096];
            want.push_back(i % 3 ? Old{o.model, {o.home.x + 1.0f, o.home.y, o.home.z}} : Old{o.model, {o.home.x + 0.1f, o.home.y, o.home.z}});
        }
        const auto oldFind = [&](const Old& w) {
            uintptr_t p = 0;
            for (auto& [q, o] : objs)
                if (o.model == w.model && dist(o.home, w.home) < kSameHomeM) p = q;
            return p;
        };
        size_t same = 0, found = 0;
        uintptr_t sum = 0;
        auto t0 = std::chrono::steady_clock::now();
        for (const Old& w : want) sum += oldFind(w);
        auto t1 = std::chrono::steady_clock::now();
        for (const Old& w : want) sum -= ix.find(w.model, w.home);
        auto t2 = std::chrono::steady_clock::now();
        for (const Old& w : want) same += oldFind(w) == ix.find(w.model, w.home), found += ix.find(w.model, w.home) != 0;
        const double was = std::chrono::duration<double, std::milli>(t1 - t0).count(), is = std::chrono::duration<double, std::milli>(t2 - t1).count();
        std::printf("        600 looked for among 900: %.3f ms before, %.3f ms now\n", was, is);
        check(same == want.size() && found == 200 && !sum, "loose: the index finds exactly what going through all of them found");
        check(is * 5 < was, "loose: and at least five times as fast");
        check(!ix.find(9999, {0, 0, 0}), "loose: a model that is not here is not found");
    }
    {  // W6: loose objects
        using namespace loosemath;
        Moved m;
        m.model = 0x1234;
        m.home = {-3341.25f, -30.5f, 4.0f};
        m.pos = {-3335.0f, -22.0f, 4.4f};
        bool same = true;
        for (float x = -1.5f; x < 1.55f; x += 0.3f)
            for (float y = -3.0f; y < 3.1f; y += 0.6f)
                for (float z = -3.0f; z < 3.1f; z += 0.6f) {
                    const Q q = fromEuler({x, y, z});
                    same = same && angle(q, fromEuler(toEuler(q))) < 0.01f;
                    // the matrix of the same turn
                    const Q c{-q.x, -q.y, -q.z, q.w};
                    float r[3][3];
                    for (int a = 0; a < 3; ++a) {
                        const Q v = mul(mul(q, {a == 0 ? 1.0f : 0, a == 1 ? 1.0f : 0, a == 2 ? 1.0f : 0, 0}), c);
                        r[a][0] = v.x, r[a][1] = v.y, r[a][2] = v.z;
                    }
                    Q back;
                    same = same && fromRows(r, back) && angle(q, back) < 0.01f;
                }
        check(same, "loose: a turn is the same as angles, as numbers sent and as the game's matrix");
        m.rot = fromEuler({1.5f, 0.2f, -2.0f});
        m.flags = REST;
        Moved n;
        check(read(write(m), n) && n.model == m.model && dist(n.home, m.home) < 1e-4f && dist(n.pos, m.pos) < 1e-4f && angle(n.rot, m.rot) < 0.01f && n.flags == REST, "loose: sent and read");
        auto d = write(m);
        d.resize(30);
        check(!read(d, n), "loose: a short one is refused");
        check(isBall(0x4FEB602C) && isBall(0xD104C203) && !isBall(0xBFDB66ED), "pool: its balls are known, a cone is none");
        Moved near;
        near.home = {0, 0, 0}, near.pos = {0.2f, 0, 0};
        check(!liesThere(near, {0, 0, 0}) && liesThere(near, {0.19f, 0, 0}) && !liesThere(near, {0.9f, 0, 0}), "loose: one knocked 20 cm off is put there, not left at its place");
        Table t;
        check(stirred(t, 5000) == Ball::Tell, "pool: a table nobody else played at: our shot is told");
        t.theirs = 5000;
        check(stirred(t, 5400) == Ball::Wait, "pool: their shot rolls: ours that are pushed are not told");
        check(stirred(t, 6000) == Ball::Back, "pool: theirs lie still: one pushed by the way goes back");
        check(stirred(t, 6800) == Ball::Tell, "pool: and then our shot is told");
        t.ours = 6800;
        check(stirred(t, 6810) == Ball::Tell && stirred(t, 9000) == Ball::Tell, "pool: every ball our shot hits is told at once");
        t.theirs = 9100;
        check(stirred(t, 9200) == Ball::Wait, "pool: until they shoot");
        const Q half = mix(fromEuler({0, 0, 0}), fromEuler({1.5f, 0, 0}), 0.5f);
        check(std::fabs(angle(half, fromEuler({0.75f, 0, 0}))) < 0.01f, "loose: half way between two turns");
    }
    {
        using oneworld::Glide;
        const float none[3] = {}, back[3] = {-3, 1, 2.4f};
        Glide g;
        check(!g.step(140, 20, 0, 0.03f, none) && g.step(140, 20, 0, 0.03f, back), "far car: asleep two frames running, it is taken along");
        check(g.off[0] == -3 && g.off[2] == 1, "far car: from where it is");
        for (int i = 0; i < 40; ++i) g.step(150, 20, 0.6f, 0.03f, none);
        check(g.on && std::fabs(g.off[0]) < 0.1f, "far car: and eased to its path");
        check(!g.step(120, 20, 0.6f, 0.03f, none), "far car: nearer, its own physics again");
        check(!g.step(130, 20, 0.6f, 0.03f, none) && !g.step(130, 20, 0.5f, 0.03f, none), "far car: one that goes is left alone");
        check(g.step(144, 20, 0.6f, 0.03f, none), "far car: past where the game puts it to sleep, at once");
        Glide n;
        check(!n.step(40, 20, 0, 0.03f, none) && !n.step(40, 20, 0, 0.03f, none), "near car: never");
        Glide p;
        check(!p.step(150, 0, 0, 0.03f, none) && !p.step(150, 0.5f, 0, 0.03f, none) && !p.step(150, 0, 0, 0.03f, none), "far car: parked, left alone");
    }
    std::printf(g_failed ? "oneworld_test: %d FAILED\n" : "oneworld_test: all ok\n", g_failed);
    return g_failed ? 1 : 0;
}
