// Crouching as the game itself keeps it (SIX M 24-12-2026). A person's movement block says how it stands (+0x14: 0 up,
// 1 crouched) and is asked to stand another way by the function behind the script command that sets a stance
// (game+0x4BE0420: person, stance, at once), which also tells a person nobody plays to stay so. It walks, aims, shoots
// and reloads crouched from there, as a player does. Before, our crouch was guessed from the head's height, and a copy
// was put in a crouched pose that ended with any other order: a friend who crouched and aimed was seen without his gun up.
#pragma once
namespace stance {
const GameFn kSet = {0x4BE0420, {0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9, 0x89, 0xD6, 0x0F, 0x94, 0xC0}, "set stance"};
bool known() {
    static int k = -1;
    if (k < 0) {
        if (!carFnsReady()) return false;
        k = headMatches(g_carBase, kSet) ? 1 : 0;
        logf("crouch: the game's own stance: %s", k ? "ready" : "not this game's code, told by the head as before");
    }
    return k == 1;
}
// How it stands: 0 up, 1 crouched, others the game's (lying); -1 not known.
int of(Ped p) {
    const uint64_t m = known() ? aimsync::motionOf(p) : 0;
    if (!plausiblePtr(m)) return -1;
    __try { return *reinterpret_cast<const int*>(m + 0x14); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// What it was last asked for; -1 not known.
int asked(Ped p) {
    const uint64_t m = known() ? aimsync::motionOf(p) : 0;
    if (!plausiblePtr(m)) return -1;
    __try { return *reinterpret_cast<const int*>(m + 0x18); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void setRaw(uint64_t e, int to, bool atOnce) {
    if (!scriptLock()) return;
    __try { reinterpret_cast<void (*)(uint64_t, int, bool)>(g_carBase + kSet.rva)(e, to, atOnce); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    scriptUnlock();
}
void set(Ped p, int to, bool atOnce) {
    const uint64_t e = known() ? resolveEntity(&p) : 0;
    if (plausiblePtr(e)) setRaw(e, to, atOnce);
}
// The motion state to force on a copy that sets off or stops: the crouched one of it while it is crouched (a standing
// one stood it up at once, half a second, at every start).
uint32_t motion(Ped p, uint32_t up) {
    if (asked(p) != 1) return up;
    return up == 0x9072A713u ? kCrouchIdle : up == 0xD827C3DBu || up == 0xFFF7E7A4u ? kCrouchWalk : up;
}
}  // namespace stance
