// SIX M: a friend's cutscene on this screen, and ours on theirs (SetVimpScenes and GetVimpScenes of client scripts).
//
// The work is sixm-share.dll's (LuzLink's network and picture code, MIT, vimp-story/luzlink-sixm of the SIX M package),
// loaded from vimp.exe's folder when a script first asks: a direct, encrypted line to each friend the server names and
// sixm-scene.exe beside it, which takes or shows the picture. Without the two files nothing here does anything.
//
// The scripts say who is on the line and who watches. Whether a cutscene plays is asked of the game right here and
// never taken from a script: nothing but a cutscene can be sent, whatever a server's script says. A script repeats its
// wishes at least every 5 s; else (the resource stopped, the server is gone) every line is closed.
// scenes=0 in vimp.ini: off. scenes=test: the script's own "scene=1" counts too (tests on one's own PC).
#pragma once

namespace sceneshare {

using StartFn = int (*)(const wchar_t*, uint32_t, void (*)(const char*));
using SetFn = void (*)(const char*);
using StateFn = int (*)(int*, uint32_t*, int);
StartFn g_start = nullptr;
SetFn g_set = nullptr;
StateFn g_state = nullptr;
std::string g_mode = "1";
std::wstring g_dir;
int g_loaded = 0;  // 1 runs, -1 not to be had
std::string g_text, g_told;
uint64_t g_askedAt = 0, g_lookAt = 0;
bool g_playing = false, g_playFault = false;
std::mutex g_lock;  // the lines the library says, from its own thread
std::vector<std::string> g_lines;

void init(const std::string& mode, const std::string& nuiHost) {
    g_mode = mode;
    const std::wstring exe = std::filesystem::u8path(nuiHost).wstring();
    const size_t cut = exe.find_last_of(L"\\/");
    g_dir = cut == std::wstring::npos ? L"" : exe.substr(0, cut);
}

bool load() {
    if (g_loaded) return g_loaded > 0;
    g_loaded = -1;
    if (g_mode == "0" || g_dir.empty()) return false;
    HMODULE m = LoadLibraryExW((g_dir + L"\\sixm-share.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) return logf("scenes: no sixm-share.dll beside vimp.exe (%lu): friends' cutscenes are not shown", GetLastError()), false;
    g_start = reinterpret_cast<StartFn>(GetProcAddress(m, "sixmShareStart"));
    g_set = reinterpret_cast<SetFn>(GetProcAddress(m, "sixmShareSet"));
    g_state = reinterpret_cast<StateFn>(GetProcAddress(m, "sixmShareState"));
    if (!g_start || !g_set || !g_state || !g_start(g_dir.c_str(), GetCurrentProcessId(), [](const char* line) {
            std::lock_guard<std::mutex> l(g_lock);
            if (g_lines.size() < 200) g_lines.push_back(line);
        }))
        return logf("scenes: sixm-share.dll did not start (is sixm-scene.exe beside it?)"), false;
    g_loaded = 1;
    logf("scenes: ready");
    return true;
}

// _IS_CUTSCENE_PLAYING
bool cutscene() {
    if (g_playFault) return false;
    __try {
        return vh::invoke<BOOL>(0x5729033625EDA6F2ull) != FALSE;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_playFault = true;
        return false;
    }
}

// SetVimpScenes(text): share.h's words. False: not to be had here.
bool set(const std::string& text) {
    if (text.size() > 2000 || !load()) return false;
    std::string s;
    std::istringstream in(text);
    for (std::string w; in >> w;)
        if (w.compare(0, 6, "scene=") != 0 || g_mode == "test") s += w + " ";
    g_text = s;
    g_askedAt = GetTickCount64();
    return true;
}

// GetVimpScenes(): is one of ours playing, is a friend's on the screen, whom we have a line to.
bool state(bool& playing, bool& shown, std::vector<uint32_t>& ids) {
    playing = g_playing;
    if (g_loaded < 0) return false;
    if (!g_loaded) return shown = false, true;
    uint32_t up[8];
    int on = 0;
    const int n = g_state(&on, up, 8);
    shown = on != 0;
    for (int i = 0; i < n && i < 8; ++i) ids.push_back(up[i]);
    return true;
}

// Every frame.
void step() {
    const uint64_t now = GetTickCount64();
    if (now - g_lookAt >= 50) {
        g_lookAt = now;
        const bool p = cutscene();
        if (p != g_playing) logf("scenes: the game's cutscene %s", p ? "starts" : "is over");
        g_playing = p;
    }
    if (g_loaded <= 0) return;
    if (!g_text.empty() && now - g_askedAt > 5000) g_text.clear();
    const std::string want = g_text.empty() ? "me=0" : g_playing ? g_text + "scene=1" : g_text;
    if (want != g_told) g_set((g_told = want).c_str());
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> l(g_lock);
        lines.swap(g_lines);
    }
    for (auto& s : lines) logf("scenes: %s", s.c_str());
}

}  // namespace sceneshare
