#pragma once
#if !defined(__SWITCH__)
#error The ModRelay Switch backend requires the Switch toolchain
#endif
#include <lib.hpp>
#include <cstring>

#define MODRELAY_HOOK_TRAMPOLINE(name) HOOK_DEFINE_TRAMPOLINE(name)
#define MODRELAY_HOOK_INLINE(name) HOOK_DEFINE_INLINE(name)

// A hook on a function main imports (an SDK function): struct Name :
// modrelay::platform::ImportHook<Name>. A native module hooks the function
// itself; a recompiled game, main's PLT stub for it
// (MODRELAY_RECOMP_INSTALL_IMPORT, backends/switch/recomp/hooks.hpp).
namespace modrelay::platform {
#ifdef MODRELAY_RECOMP
template<class Derived> using ImportHook = exl::hook::impl::ImportHook<Derived>;
#else
template<class Derived> using ImportHook = exl::hook::impl::TrampolineHook<Derived>;
#endif
}

#ifdef MODRELAY_RECOMP
namespace modrelay::recomp {
void restore_hooked(uintptr_t address, void* bytes, size_t size);
}
#endif

namespace modrelay::platform {
using InlineContext = exl::hook::InlineCtx;
inline auto main_base() { return exl::util::modules::GetTargetStart(); }
template<class Value> bool main_matches(uintptr_t offset, Value expected) {
    const auto& module = exl::util::GetMainModuleInfo();
    if (offset >= module.m_Total.m_Size) return false;
    const uintptr_t address = module.m_Total.m_Start + offset;
    const auto contains = [&](const exl::util::Range& range) {
        return range.InRange(address) && range.GetEnd() - address >= sizeof(Value);
    };
    if (!contains(module.m_Text) && !contains(module.m_Rodata) && !contains(module.m_Data))
        return false;
    Value actual{};
    std::memcpy(&actual, reinterpret_cast<const void*>(address), sizeof(actual));
#ifdef MODRELAY_RECOMP
    // Hooks are already in main: compare against the game's own instructions.
    modrelay::recomp::restore_hooked(address, &actual, sizeof(actual));
#endif
    return actual == expected;
}
// A main function the module calls (or jumps into) at a constant offset.
// Recompiled games get the offset as an entry point; their lifter may not
// find a target that only the module reaches.
ALWAYS_INLINE uintptr_t main_entry(uintptr_t offset) {
#ifdef MODRELAY_RECOMP
    asm volatile(".pushsection .modrelay.seeds,\"\",%%progbits\n.balign 8\n.quad %c0\n.popsection"
                 :: "i"(offset));
#endif
    return main_base() + offset;
}
template<class Function> ALWAYS_INLINE Function main_function(uintptr_t offset) {
    return reinterpret_cast<Function>(main_entry(offset));
}
// A field of one of the game's objects: the T at offset in it.
template<class T> ALWAYS_INLINE T& field(uintptr_t object, size_t offset = 0) {
    return *reinterpret_cast<T*>(object + offset);
}
template<class T> ALWAYS_INLINE T& field(const void* object, size_t offset = 0) {
    return field<T>(reinterpret_cast<uintptr_t>(object), offset);
}
// The function in an object's virtual table, at offset in that table.
template<class Function> ALWAYS_INLINE Function virtual_function(uintptr_t object, size_t offset) {
    return reinterpret_cast<Function>(field<uintptr_t>(field<uintptr_t>(object), offset));
}
inline void initialize_hooks() { exl::hook::Initialize(); }
#ifdef MODRELAY_RECOMP
// The counter the SDK reads itself (nn::os::GetSystemTick): a recompilation
// lifts this read with the game's code, and needs no extra supervisor call.
inline uint64_t ticks() {
    uint64_t value;
    asm volatile("mrs %0, cntpct_el0" : "=r"(value));
    return value;
}
#else
inline auto ticks() { return svcGetSystemTick(); }
#endif
inline void log(const char* text, size_t size) { svcOutputDebugString(text, size); }
[[noreturn]] inline void abort(const char* message) { EXL_ABORT(message); }
}
