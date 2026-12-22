// Crashes and hangs of the game, written into our log (vimp-<name>.log), so a game that closes or stands still
// leaves its reason in it (the beta.8 test: inuckles's game stopped writing at 12:29:14 and the server only said
// "lost connection"; nothing said why). Included by vimp.cpp; the part with no game in it is crashlog.h.
//
// - crash_log=1 (the default): a filter for exceptions nobody handles. It writes the code, where (module+offset),
//   what an access violation touched, which thread, our step (g_step) and the stack, then hands the exception on to
//   the filter that was there before (the game's own crash handling goes on as before). Written with WriteFile on
//   the log's own handle, not fprintf: the thread that crashed may hold the C runtime's lock on the file. Checked
//   again every 5 s: a filter set after ours (the game's) stays, behind ours.
// - hang_log_ms=5000 (the default; 0: off): a thread of its own sees when our pass last started. When it is that
//   old it writes "hang:" with where the script thread is (its stack, read while it is held for a moment), again
//   every 15 s while it stays, and "hang: over" when a pass runs again. A loading screen also stops our pass: those
//   lines then say so (the game not in front, or a long load), nothing is done about it.
//
// Log lines start "crash:" and "hang:". VI:MP's own.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "crashlog.h"

#include <io.h>

namespace crashwatch {

std::atomic<uint64_t> g_beat{0};        // when our pass last started (nowMs)
std::atomic<DWORD> g_scriptThread{0};   // the thread tick() runs on
HANDLE g_out = INVALID_HANDLE_VALUE;    // our log's handle, for the crash lines
LPTOP_LEVEL_EXCEPTION_FILTER g_prev = nullptr;
volatile LONG g_crashed = 0;

// Where an address is: "module+0xOFFSET", or the bare address in no module.
void where(uint64_t addr, char* out, size_t n) {
    HMODULE m = nullptr;
    char path[MAX_PATH] = "";
    if (addr && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCSTR>(addr), &m) &&
        m && GetModuleFileNameA(m, path, MAX_PATH)) {
        const char* base = path;
        for (const char* p = path; *p; ++p)
            if (*p == '\\' || *p == '/') base = p + 1;
        snprintf(out, n, "%s+0x%llX", base, static_cast<unsigned long long>(addr - reinterpret_cast<uint64_t>(m)));
    } else {
        snprintf(out, n, "0x%llX", static_cast<unsigned long long>(addr));
    }
}

// Up to `max` return addresses from a thread's context (x64 unwind data); a bad frame ends it.
// (A reference: a CONTEXT is 16-aligned and cannot be passed by value.)
int walk(const CONTEXT& from, uint64_t* out, int max) {
    int n = 0;
    CONTEXT ctx = from;
    __try {
        while (n < max && ctx.Rip) {
            out[n++] = ctx.Rip;
            DWORD64 image = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image, nullptr);
            if (!fn) {  // a leaf function: its return address is on top of the stack
                ctx.Rip = *reinterpret_cast<DWORD64*>(ctx.Rsp);
                ctx.Rsp += 8;
            } else {
                void* data = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, ctx.Rip, fn, &ctx, &data, &frame, nullptr);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return n;
}

// "a <- b <- c": the addresses by module.
void stackText(const uint64_t* at, int n, char* out, size_t size) {
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < n && used + 48 < size; ++i) {
        char w[96];
        where(at[i], w, sizeof w);
        int k = snprintf(out + used, size - used, "%s%s", i ? " <- " : "", w);
        if (k < 0) break;
        used += static_cast<size_t>(k);
    }
}

// A line into our log through its own handle (the crash lines), timed as logf times them, ended as its text mode
// ends them (\r\n).
void rawLine(const char* fmt, ...) {
    if (g_out == INVALID_HANDLE_VALUE) return;
    char body[1536], line[1700];
    va_list a;
    va_start(a, fmt);
    vsnprintf(body, sizeof body, fmt, a);
    va_end(a);
    SYSTEMTIME t;
    GetLocalTime(&t);
    uint32_t srv = 0;
    int n = logServerTime(srv)
                ? snprintf(line, sizeof line, "[%02d:%02d:%02d.%03d s%u.%03u] %s\r\n", t.wHour, t.wMinute, t.wSecond,
                           t.wMilliseconds, srv / 1000, srv % 1000, body)
                : snprintf(line, sizeof line, "[%02d:%02d:%02d.%03d] %s\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                           body);
    if (n <= 0) return;
    DWORD wrote = 0;
    WriteFile(g_out, line, static_cast<DWORD>(std::min<size_t>(static_cast<size_t>(n), sizeof line - 1)), &wrote, nullptr);
    FlushFileBuffers(g_out);
}

// True while this thread is in onCrash. After ViceHook reloads its plugins (Insert), the old vimp.asi can stay
// loaded next to the new one, and each copy's keepFilter puts its onCrash on top and keeps the other's as the one
// before it: A -> B -> A -> ... until the stack runs out (0xC00000FD, blamed on vimp.asi, seen with 0.3.5-beta.8).
// A filter that comes back to itself ends the chain there.
thread_local bool t_inCrash = false;

LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    if (t_inCrash) return EXCEPTION_CONTINUE_SEARCH;
    t_inCrash = true;
    struct Leave {
        ~Leave() { t_inCrash = false; }
    } leave;
    if (e && e->ExceptionRecord && InterlockedExchange(&g_crashed, 1) == 0) {
        const EXCEPTION_RECORD& r = *e->ExceptionRecord;
        uint32_t code = static_cast<uint32_t>(r.ExceptionCode);
        const char* name = crashlog::codeName(code);
        char at[128], extra[160] = "";
        where(reinterpret_cast<uint64_t>(r.ExceptionAddress), at, sizeof at);
        if ((code == 0xC0000005u || code == 0xC0000006u) && r.NumberParameters >= 2)
            snprintf(extra, sizeof extra, ", %s 0x%llX", crashlog::accessName(r.ExceptionInformation[0]),
                     static_cast<unsigned long long>(r.ExceptionInformation[1]));
        DWORD tid = GetCurrentThreadId();
        rawLine("crash: the game is closing: %s (0x%08X) at %s%s, thread %lu (%s), our step %s", name ? name : "an exception",
                code, at, extra, tid, tid == g_scriptThread.load() ? "our script thread" : "not our script thread",
                *g_step ? g_step : "-");
        if (e->ContextRecord) {
            uint64_t frames[24];
            int n = walk(*e->ContextRecord, frames, 24);
            static char text[1400];
            stackText(frames, n, text, sizeof text);
            rawLine("crash: stack: %s", n ? text : "(not read)");
        }
        rawLine("crash: (crash_log=1 wrote this; Windows' Event Viewer, Application, has the same as event 1000)");
    }
    return g_prev ? g_prev(e) : EXCEPTION_CONTINUE_SEARCH;
}

// Ours on top; a filter set after ours (the game's) is kept behind it.
void keepFilter() {
    static bool first = true;
    LPTOP_LEVEL_EXCEPTION_FILTER was = SetUnhandledExceptionFilter(onCrash);
    if (was != onCrash) {
        g_prev = was;
        static int said = 0;
        if (was && said++ < 4) {
            char w[128];
            where(reinterpret_cast<uint64_t>(was), w, sizeof w);
            logf(first ? "crash: the crash filter that was there (%s) runs after ours"
                       : "crash: a crash filter (%s) was set after ours: ours goes first again, then it", w);
        }
    }
    first = false;
}

// Where a thread is now: held for the moment its context and stack are read.
int threadStack(DWORD tid, uint64_t* out, int max) {
    if (!tid) return 0;
    HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!h) return 0;
    int n = 0;
    if (SuspendThread(h) != static_cast<DWORD>(-1)) {
        CONTEXT ctx = {};
        ctx.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(h, &ctx)) n = walk(ctx, out, max);
        ResumeThread(h);
    }
    CloseHandle(h);
    return n;
}

int scriptStack(uint64_t* out, int max) { return threadStack(g_scriptThread.load(), out, max); }

uint64_t cpuOf(DWORD tid) {
    HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, tid);
    if (!h) return 0;
    FILETIME a, b, k, u;
    uint64_t t = 0;
    if (GetThreadTimes(h, &a, &b, &k, &u))
        t = (static_cast<uint64_t>(k.dwHighDateTime) << 32 | k.dwLowDateTime) + (static_cast<uint64_t>(u.dwHighDateTime) << 32 | u.dwLowDateTime);
    CloseHandle(h);
    return t / 10000;  // ms
}

// SIX M: the script thread only waits in such a stand-still; the one that holds the game up is another. The threads
// that used the processor in the last 0.4 s, and those in the middle of one of the game's jobs (its runner calls them
// from +0x221C29A), each with its stack.
void sayBusy() {
    std::vector<std::pair<DWORD, uint64_t>> all;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 e = {sizeof e};
    const DWORD pid = GetCurrentProcessId(), me = GetCurrentThreadId();
    for (BOOL ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e))
        if (e.th32OwnerProcessID == pid && e.th32ThreadID != me) all.push_back({e.th32ThreadID, cpuOf(e.th32ThreadID)});
    CloseHandle(snap);
    Sleep(400);
    for (auto& t : all) t.second = cpuOf(t.first) - t.second;
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    int said = 0;
    static char text[1200];
    for (auto& t : all) {
        if (said >= 8) break;
        uint64_t f[20];
        const int n = threadStack(t.first, f, 20);
        if (n <= 0) continue;
        stackText(f, n, text, sizeof text);
        const bool job = std::strstr(text, "+0x221C29C") != nullptr;
        if (t.second < 40 && !job) continue;
        ++said;
        logf("hang: thread %lu%s used %llu ms of the last 400: %s", t.first, job ? " (in a job of the game's)" : "",
             static_cast<unsigned long long>(t.second), text);
    }
}

// SIX M: the game's script lock. Its natives take it and give it back; a call that faulted under one of our guards
// left it taken, and the game stood still for good (the next thread that called a native waited for it). ViceHook
// gives it back after a native that faults (third_party/vicehook-patches/0002). Here: a pass of ours that ends with
// it taken more often than it began gives it back too and says so, and a stand-still names who has it.
struct ScriptLock {
    volatile uint64_t state;  // high half: the owner's thread id, all ones when free; low half: who waits
    uint64_t signals;
    volatile int depth;
};
constexpr uintptr_t kScriptLock = 0xAAD44E0, kScriptUnlock = 0x4D9DAB0;  // 1.0.2.1
ScriptLock* g_scriptLock = nullptr;
void (*g_scriptUnlock)(ScriptLock*) = nullptr;
int g_lockDepth = 0;
uint32_t g_lockGiven = 0;

void findLock() {
    static bool looked = false;
    if (looked) return;
    looked = true;
    const uint8_t start[] = {0x48, 0x8B, 0x01, 0xFF, 0x49, 0x10, 0x75};  // mov rax,[rcx]; dec [rcx+10h]; jne
    uint8_t is[sizeof start] = {};
    const uintptr_t base = reinterpret_cast<uintptr_t>(getGameBase());
    SIZE_T got = 0;
    const bool ok = base && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(base + kScriptUnlock), is, sizeof is, &got) &&
                    got == sizeof is && !std::memcmp(is, start, sizeof is);
    if (ok) {
        g_scriptLock = reinterpret_cast<ScriptLock*>(base + kScriptLock);
        g_scriptUnlock = reinterpret_cast<void (*)(ScriptLock*)>(base + kScriptUnlock);
    }
    logf("script lock: %s", ok ? "watched: a pass that ends with it taken gives it back" : "not found in this build");
}
int lockDepth() {
    return g_scriptLock && static_cast<uint32_t>(g_scriptLock->state >> 32) == GetCurrentThreadId() ? g_scriptLock->depth : 0;
}
void passBegins() {
    findLock();
    g_lockDepth = lockDepth();
}
void passEnds() {
    int back = 0;
    for (; back < 16 && lockDepth() > g_lockDepth; ++back) g_scriptUnlock(g_scriptLock);
    if (back && (++g_lockGiven <= 20 || !(g_lockGiven & 63)))
        logf("script lock: our pass ended with it taken %d time(s) too many: given back (%u so far), last step %s", back, g_lockGiven,
             *g_step ? g_step : "-");
}

void sayLock() {
    if (!g_scriptLock) return;
    const uint64_t s = g_scriptLock->state;
    const DWORD owner = static_cast<DWORD>(s >> 32);
    if (owner == 0xFFFFFFFFu) return logf("hang: the script lock is free, %u wait", static_cast<unsigned>(s & 0xFFFFFFFFu));
    uint64_t f[20];
    const int n = threadStack(owner, f, 20);
    static char text[1200];
    stackText(f, n, text, sizeof text);
    logf("hang: the script lock: thread %lu%s has it %d time(s), %u wait; it is at: %s", owner,
         owner == g_scriptThread.load() ? " (our script thread)" : "", g_scriptLock->depth, static_cast<unsigned>(s & 0xFFFFFFFFu),
         n > 0 ? text : "(no such thread any more)");
}

void sayHang(const char* what, uint64_t standing) {
    uint64_t frames[20];
    int n = scriptStack(frames, 20);
    static char text[1200];
    stackText(frames, n, text, sizeof text);
    logf("hang: %s %.1f s (our step %s, game in front %d); the script thread is at: %s", what, standing / 1000.0,
         *g_step ? g_step : "-", gameInFront() ? 1 : 0, n ? text : "(not read)");
}

// From scriptMain, before the loop: the crash filter and the hang watch.
void start(bool crashLog, int hangMs) {
    if (crashLog) {
        logf("crash: crash_log=1: a crash of the game is written here");  // opens the log if it is not yet
        if (g_log) {
            HANDLE h = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(g_log)));
            if (h != INVALID_HANDLE_VALUE && !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &g_out, 0, FALSE,
                                                               DUPLICATE_SAME_ACCESS))
                g_out = INVALID_HANDLE_VALUE;
        }
        keepFilter();
    }
    if (!crashLog && hangMs <= 0) return;
    if (hangMs > 0) logf("hang: hang_log_ms=%d: the game standing still that long is written here", hangMs);
    std::thread([crashLog, hangMs] {
        crashlog::Watch w;
        w.hangMs = hangMs > 0 ? static_cast<uint64_t>(hangMs) : 0;
        uint64_t lastFilter = nowMs();
        while (g_keepAlive) {
            Sleep(250);
            uint64_t now = nowMs();
            switch (w.check(now, g_beat.load())) {
            case crashlog::Watch::STUCK: sayHang("our pass has not run for", w.standing(now)); sayLock(); sayBusy(); break;
            case crashlog::Watch::STILL: sayHang("still standing:", w.standing(now)); break;
            case crashlog::Watch::OVER: logf("hang: over: our pass ran again after %.1f s", w.lasted / 1000.0); break;
            default: break;
            }
            if (crashLog && now - lastFilter >= 5000) {
                lastFilter = now;
                keepFilter();
            }
        }
    }).detach();
}

// From tick(), as a pass starts.
inline void beat(uint64_t now) {
    g_beat.store(now);
    if (!g_scriptThread.load()) g_scriptThread.store(GetCurrentThreadId());
}

}  // namespace crashwatch
