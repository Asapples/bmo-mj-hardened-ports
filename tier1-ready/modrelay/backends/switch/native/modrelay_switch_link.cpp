#include "../system/sdk_symbol.hpp"
#include <modrelay/native.h>

// Each socket call is a request to the system's socket service, and poses
// flow every frame. This thread owns the transport so the game thread never
// waits on the network.
namespace {
using modrelay::switch_native::sdk_symbol;

// nn::os::ThreadType, which the SDK fills in.
struct alignas(16) ThreadType { unsigned char bytes[0x1C0]; };
ThreadType thread;
alignas(0x1000) unsigned char stack[0x10000];
constexpr int64_t pollPeriodNs = 4'000'000;
// nn::TimeSpan holds nanoseconds and is passed in a register.
void (*sleepThread)(int64_t) = nullptr;
// Link state seen by the game thread at its previous frame.
bool started = false, reachedServer = false;
uint32_t seenAttempts = 0;
mr_transfer_status seenStatus{};

void link_thread(void* argument) {
    auto* link = static_cast<mr_link*>(argument);
    while (mr_link_poll(link)) sleepThread(pollPeriodNs);
    // The title ends its process next.
    for (;;) sleepThread(pollPeriodNs * 25);
}
}

extern "C" bool mr_switch_link_start(mr_link* link) {
    if (link->thread) return true;
    using ThreadFunction = void (*)(void*);
    const auto create = sdk_symbol<uint32_t (*)(ThreadType*, ThreadFunction, void*, void*, size_t, int)>(
        "_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi");
    const auto start = sdk_symbol<void (*)(ThreadType*)>("_ZN2nn2os11StartThreadEPNS0_10ThreadTypeE");
    const auto current = sdk_symbol<ThreadType* (*)()>("_ZN2nn2os16GetCurrentThreadEv");
    const auto priority = sdk_symbol<int (*)(const ThreadType*)>("_ZN2nn2os17GetThreadPriorityEPKNS0_10ThreadTypeE");
    const auto name = sdk_symbol<void (*)(ThreadType*, const char*)>(
        "_ZN2nn2os20SetThreadNamePointerEPNS0_10ThreadTypeEPKc");
    const auto cores = sdk_symbol<uint64_t (*)()>("_ZN2nn2os26GetThreadAvailableCoreMaskEv");
    const auto core = sdk_symbol<int (*)()>("_ZN2nn2os20GetCurrentCoreNumberEv");
    const auto setCores = sdk_symbol<void (*)(ThreadType*, int, uint64_t)>(
        "_ZN2nn2os17SetThreadCoreMaskEPNS0_10ThreadTypeEim");
    sleepThread = sdk_symbol<void (*)(int64_t)>("_ZN2nn2os11SleepThreadENS_8TimeSpanE");
    if (!create || !start || !current || !priority || !sleepThread) return false;
    // Just below the calling game thread (larger is lower, 31 the lowest), so
    // packing and parsing poses never preempt it.
    const int callerPriority = priority(current());
    if (create(&thread, link_thread, link, stack, sizeof(stack), callerPriority < 31 ? callerPriority + 1 : 31))
        return false;
    if (name) name(&thread, "ModRelayLink");
    // Any core the game may use, preferably another than the caller's, which
    // nn::os would otherwise share with it.
    const uint64_t mask = cores ? cores() : 0;
    if (setCores && core && (mask & (mask - 1))) {
        const int busy = core();
        int ideal = 63 - __builtin_clzll(mask);
        if (ideal == busy) ideal = __builtin_ctzll(mask);
        setCores(&thread, ideal, mask);
    }
    link->thread = 1;
    start(&thread);
    return true;
}

extern "C" uint32_t mr_switch_link_update(mr_link* link) {
    uint32_t error = 0;
    // The SDK applet API needs the game's initialized thread-local state.
    if (mr_link_keyboard_due(link) && mr_link_keyboard(link) == MR_TRANSFER_UNAVAILABLE)
        error = mr_switch_keyboard_error();
    if (!started) {
        started = true;
        seenAttempts = link->connect_attempts;
        seenStatus = link->transport->status;
        mr_switch_link_start(link);
    }
    if (!link->thread) mr_link_poll(link);
    // A failed attempt, or a session lost since the last frame.
    const auto attempts = __atomic_load_n(&link->connect_attempts, __ATOMIC_ACQUIRE);
    const auto status = __atomic_load_n(&link->transport->status, __ATOMIC_ACQUIRE);
    const bool attempted = attempts != seenAttempts;
    // A session that reached the server and then ended (server closed, lost
    // network) simply returns to "Connexion"; only a failed attempt reports.
    if (attempted) reachedServer = false;
    if (mr_link_connected(link)) reachedServer = true;
    if (attempted && link->connect_status != MR_TRANSFER_PENDING)
        error = mr_switch_network_error();
    else if (!reachedServer && status == MR_TRANSFER_DISCONNECTED &&
             status != (attempted ? MR_TRANSFER_PENDING : seenStatus))
        error = mr_switch_network_error();
    seenAttempts = attempts;
    seenStatus = status;
    return error;
}
