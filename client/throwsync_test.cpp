// throwsync_test: a thrown or fired projectile seen flying (throwsync.h), no game.
#include "throwsync.h"

#include <cstdio>

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_failed;
        std::printf("FAIL: %s\n", what);
    }
}

static bool near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

int main() {
    using namespace throwsync;
    {
        Launch l;
        l.weapon = 0x12345678u;
        l.pos[0] = 10;
        l.pos[1] = -20;
        l.pos[2] = 5;
        l.vel[0] = 8;
        l.vel[1] = 2;
        l.vel[2] = 6;
        l.model = 0x1122334455667788ull;
        l.az = -9.8f;
        auto d = encode(l);
        check(d.size() == kSize, "40 bytes");
        Launch r;
        check(decode(d, r), "read back");
        check(r.weapon == l.weapon && r.model == l.model && near(r.az, -9.8f) && near(r.vel[2], 6) && near(r.pos[1], -20), "the same values");
        std::vector<uint8_t> old(d.begin(), d.begin() + kOldSize);
        check(!decode(old, r), "an older game's 28-byte message is not shown");
        Launch bad = l;
        bad.model = 0;
        check(!decode(encode(bad), r), "no model: not shown");
        bad = l;
        bad.vel[0] = 1000;
        check(!decode(encode(bad), r), "too fast: not shown");
        bad = l;
        bad.az = 5;
        check(!decode(encode(bad), r), "a fall upwards: not shown");
        bad = l;
        bad.pos[2] = std::nanf("");
        check(!decode(encode(bad), r), "not a number: not shown");
    }
    {
        check(near(gravityFrom(6.0f, 4.53f, 150), -9.8f, 0.05f), "a thrown grenade's fall");
        check(gravityFrom(30.0f, 30.0f, 150) == 0, "a rocket does not fall");
        check(gravityFrom(-2.0f, 4.0f, 150) == 0, "a bounce up is no fall");
        check(gravityFrom(6.0f, -20.0f, 150) == kGravityMin, "a fall too fast is capped");
        check(gravityFrom(1, 0, 0) == 0, "no time between the reads: no fall");
    }
    {
        Measure m;
        Launch l;
        l.vel[2] = 6;
        l.model = 1;
        m.start(l, 1000);
        check(!m.due(1100) && m.due(1150), "measured again after 150 ms");
        Launch out = m.finish(true, 4.53f, 1150);
        check(!m.on && near(out.az, -9.8f, 0.05f), "the fall measured");
        m.start(l, 2000);
        out = m.finish(false, 0, 2150);
        check(out.az == 0, "gone by then (a rocket that hit): no fall");
    }
    {
        Flight f;
        f.l.pos[2] = 10;
        f.l.vel[0] = 10;
        f.l.vel[2] = 5;
        f.l.az = -10;
        f.start = 1000;
        float p[3];
        f.where(2000, p);
        check(near(p[0], 10) && near(p[2], 10), "one second in: 10 m along, back at its height");
        f.where(1500, p);
        check(near(p[2], 11.25f), "half a second in: at the top of its curve");
        f.land(1500, true, 0);
        check(!f.resting, "rising: not landed");
        f.land(3000, true, 0);  // t=2: z = 10 + 10 - 20 = 0
        check(f.resting && near(f.rest[2], kRestAbove) && near(f.rest[0], 20), "falling to the ground: rests on it");
        f.where(5000, p);
        check(near(p[0], 20), "at rest it stays");
        check(!f.expired(3000 + kRestMaxMs - 1) && f.expired(3000 + kRestMaxMs), "at rest: removed after kRestMaxMs");
        float boom[3] = {22, 0, 0};
        check(f.nearBoom(boom, 5000), "an explosion 2 m away ends it");
        boom[0] = 40;
        check(!f.nearBoom(boom, 5000), "one 20 m away does not");
    }
    {
        Flight f;
        f.l.vel[1] = 40;
        f.start = 0;
        f.land(100, false, 0);
        check(!f.resting, "no ground read: flies on");
        check(!f.expired(kFlyMaxMs - 1) && f.expired(kFlyMaxMs), "flying: removed after kFlyMaxMs");
        float pitch = 1, heading = 1;
        float v[3] = {0, 40, 0};
        facing(v, pitch, heading);
        check(near(pitch, 0) && near(heading, 0), "flying along +y: heading 0");
        float v2[3] = {-10, 0, 10};
        facing(v2, pitch, heading);
        check(near(heading, 1.5708f) && near(pitch, 0.7854f), "to -x and up: heading 90 degrees left, pitch 45");
    }
    {   // SIX M: where a thrown thing really goes (Where, Teller, Track)
        Launch l;
        l.model = 1;
        l.seq = 7;
        Launch r;
        check(encode(l).size() == kSeqSize && decode(encode(l), r) && r.seq == 7, "a launch with its number");
        l.seq = 0;
        check(encode(l).size() == kSize && decode(encode(l), r) && r.seq == 0, "a launch without: as before");
        Where w;
        w.seq = 3;
        w.ms = 5000;
        w.model = 9;
        w.pos[1] = -4;
        w.vel[2] = 2;
        w.rot[0] = 1;
        w.flags = kResting;
        Where q;
        check(encodeWhere(w).size() == kWhereSize && decodeWhere(encodeWhere(w), q) && q.seq == 3 && q.ms == 5000 && q.model == 9 &&
                  near(q.pos[1], -4) && near(q.vel[2], 2) && near(q.rot[0], 1) && q.flags == kResting, "where it is: read back");
        w.pos[0] = std::nanf("");
        check(!decodeWhere(encodeWhere(w), q), "where it is: not a number is not taken");
    }
    {
        uint16_t who = 0;
        uint32_t seq = 0;
        check(decodeTake(encodeTake(513, 70000), who, seq) && who == 513 && seq == 70000, "asking for a ball: read back");
        check(!decodeTake({1, 2, 3}, who, seq) && !decodeTake(encodeTake(1, 0), who, seq), "asking for nothing: not taken");
        const uint64_t by = takenBy(0x665A20B5u, 513);
        check((by & 0xFFFF) == 513 && static_cast<uint32_t>(by >> 16) == 0x665A20B5u, "who has it, and what");
    }
    {
        Teller t;
        float v[3] = {4, 0, 3};
        check(t.due(v, -9.8f, 1000), "said at once");
        v[2] = 3 - 0.098f;
        check(!t.due(v, -9.8f, 1010), "falling as it should: not said again yet");
        v[2] = 3 - 0.49f;
        check(t.due(v, -9.8f, 1050), "every 50 ms");
        v[2] = 2.4f;
        check(!t.due(v, -9.8f, 1060), "10 ms on");
        v[2] = -2;
        v[0] = -4;
        check(t.due(v, -9.8f, 1070), "a bounce off the board: said at once");
        float still[3] = {0, 0, 0};
        check(t.due(still, -9.8f, 1200) && t.rested, "come to rest: said");
        check(!t.due(still, -9.8f, 2000), "lying still: rarely");
        check(t.due(still, -9.8f, 1200 + kSayRestMs), "but it goes on being said");
    }
    {   // A ball that drops from 3 m, bounces and rises: the other game shows the bounce, not a ball through the floor.
        Track k;
        Teller t;
        float worst = 0, lowest = 9;
        float z = 3, vz = 0;
        std::vector<std::pair<uint64_t, float>> truth;
        const uint64_t lag = 60, skew = 777000;
        std::vector<std::pair<uint64_t, Where>> wire;
        for (uint64_t ms = 1000; ms < 3500; ms += 10) {
            vz += -9.8f * 0.01f;
            z += vz * 0.01f;
            if (z < 0.12f) {
                z = 0.12f;
                vz = -vz * 0.75f;
            }
            truth.push_back({ms, z});
            float v[3] = {0, 0, vz};
            if (t.due(v, -9.8f, ms)) {
                Where w;
                w.seq = 1;
                w.model = 1;
                w.ms = static_cast<uint32_t>(ms);
                w.pos[2] = z;
                w.vel[2] = vz;
                wire.push_back({ms + lag + (ms / 10 % 3) * 10, w});
            }
        }
        size_t next = 0;
        int shown = 0;
        for (uint64_t ms = 1000; ms < 3400; ms += 10) {
            while (next < wire.size() && wire[next].first <= ms) k.hear(wire[next].second, skew + wire[next].first), ++next;
            float p[3], rot[3];
            if (!k.where(skew + ms, p, rot)) continue;
            ++shown;
            lowest = std::fmin(lowest, p[2]);
            const int64_t at = static_cast<int64_t>(ms) - static_cast<int64_t>(lag + kBehindMs);
            for (auto& [m, h] : truth)
                if (static_cast<int64_t>(m) == at) worst = std::fmax(worst, std::fabs(h - p[2]));
        }
        std::printf("  bounce: %d frames shown, %.3f m off at worst, lowest %.3f m, %zu messages\n", shown, worst, lowest, wire.size());
        check(shown > 200 && worst < 0.10f, "a bouncing ball is within 10 cm of the thrower's all the way");
        check(lowest > 0.05f, "and never through the floor");
        check(!k.ended(skew + 3400) && k.ended(skew + 3500 + kSilentMs + 200), "told nothing for long: taken away");
        check(!k.ended(k.heardAt - 1), "heard after this frame's clock was read: not silence");
        Where g;
        g.flags = kGone;
        k.hear(g, skew + 3500);
        check(k.ended(skew + 3500), "picked up by its thrower: gone here too");
    }
    std::printf("throwsync_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
