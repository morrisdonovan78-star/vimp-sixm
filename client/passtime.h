// SIX M: what each step of our pass costs a frame (sync_log=1): the frame rate of the players is ours to keep, and
// "it got slower" is no answer to where. Every step ends with a lap; every 10 s the average pass and its dearest steps
// go to the log. Included in vimp.cpp's namespace.
#pragma once

#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace passtime {

struct Step {
    const char* name;
    int64_t ticks = 0, most = 0;
};
std::vector<Step> g_steps;
int64_t g_last = 0, g_first = 0, g_since = 0, g_total = 0, g_worst = 0;
uint32_t g_passes = 0;
size_t g_at = 0;

inline int64_t clockNow() {
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}

void begins() {
    g_last = g_first = clockNow();
    g_at = 0;
}

// The time since the last lap was this step's. The laps of a pass come in one order, so the next one is nearly always
// the one looked at first.
void lap(const char* name) {
    const int64_t t = clockNow();
    size_t i = g_at, n = g_steps.size();
    for (size_t k = 0; k < n; ++k, i = i + 1 < n ? i + 1 : 0)
        if (i < n && g_steps[i].name == name) break;
        else if (k + 1 == n) i = n;
    if (i >= n || g_steps[i].name != name) {
        i = n;
        g_steps.push_back({name});
    }
    const int64_t d = t - g_last;
    g_steps[i].ticks += d;
    g_steps[i].most = (std::max)(g_steps[i].most, d);
    g_at = i + 1 < g_steps.size() ? i + 1 : 0;
    g_last = t;
}

void ends(bool say) {
    lap("rest");
    const int64_t d = g_last - g_first;
    g_total += d;
    g_worst = (std::max)(g_worst, d);
    ++g_passes;
    static const int64_t freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f.QuadPart > 0 ? f.QuadPart : 1; }();
    if (!g_since) g_since = g_last;
    if (g_last - g_since < 10 * freq) return;
    if (say) {
        const double ms = 1000.0 / static_cast<double>(freq) / g_passes;
        std::vector<Step> by = g_steps;
        std::sort(by.begin(), by.end(), [](const Step& a, const Step& b) { return a.ticks > b.ticks; });
        std::string text;
        for (size_t i = 0; i < by.size() && i < 10; ++i) {
            char one[80];
            std::snprintf(one, sizeof one, "%s%s %.2f (%.1f)", i ? ", " : "", by[i].name, by[i].ticks * ms, by[i].most * 1000.0 / static_cast<double>(freq));
            text += one;
        }
        logf("pass: %.2f ms a frame, %.1f at most, %u frames; %s", g_total * ms, g_worst * 1000.0 / static_cast<double>(freq), g_passes, text.c_str());
    }
    for (Step& s : g_steps) s.ticks = s.most = 0;
    g_total = g_worst = 0;
    g_passes = 0;
    g_since = g_last;
}

}  // namespace passtime
