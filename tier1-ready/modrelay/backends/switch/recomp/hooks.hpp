#pragma once
// Static hooks for recompiled games (MODRELAY_RECOMP).
//
// Nothing is written to code at run time. InstallAtOffset records the hook in
// the ELF's .modrelay.hooks section and raises the hook's flag; the ModRelay
// recomp toolkit later branches main to the hook's slot and fills the slot
// (backends/recomp/modrelay_recomp/switch.py describes it). Until its flag is
// raised, a hooked function runs unchanged, as with exlaunch before install.
#include <common.hpp>
#include <lib/util/modules.hpp>
#include <type_traits>
#include <utility>

namespace modrelay::recomp {
inline constexpr uintptr_t OrigOffset = 0x20;
enum Kind : unsigned { Function = 0, Inline = 1, InlineFloat = 2 };
template<class> inline constexpr bool Unsupported = false;

inline bool raised(const uint32_t& flag) { return __atomic_load_n(&flag, __ATOMIC_ACQUIRE) != 0; }
inline void raise(uint32_t& flag) { __atomic_store_n(&flag, 1, __ATOMIC_RELEASE); }
// The flag of every import hook, raised from the start: main never runs the
// slot's moved instructions. A PLT stub loads its target into x17, which a
// far branch back into main would overwrite.
inline uint32_t ImportActive = 1;
// s_Got before the toolkit writes it.
inline constexpr uint64_t NoGot = ~uint64_t(0);
}

// One 128-byte slot per hook, blank (BRK) until the toolkit fills it.
#define MODRELAY_RECOMP_BRK8                                                                       \
    0xd4200000, 0xd4200000, 0xd4200000, 0xd4200000, 0xd4200000, 0xd4200000, 0xd4200000, 0xd4200000
#define MODRELAY_RECOMP_SLOT                                                                       \
    alignas(16) inline static const uint32_t s_Slot[32]                                            \
        __attribute__((section(".text.modrelay_slots"), used)) = {                                 \
        MODRELAY_RECOMP_BRK8, MODRELAY_RECOMP_BRK8, MODRELAY_RECOMP_BRK8, MODRELAY_RECOMP_BRK8};   \
    inline static uint32_t s_Active = 0

// The offset must be a compile-time constant, as for every ModRelay hook.
#define MODRELAY_RECOMP_RECORD(offset, kind, callback)                                            \
    asm volatile(".pushsection .modrelay.hooks,\"\",%%progbits\n"                                 \
                 ".balign 8\n.quad %c0, %c1, %c2, %c3, %c4\n.popsection"                           \
                 :: "i"(offset), "i"(kind), "S"(s_Slot), "S"(callback), "S"(&s_Active));           \
    asm volatile("" :: "r"(s_Slot), "r"(callback) : "memory")

// A hook on a function main imports (an SDK function, ImportHook), named by
// its symbol, a string literal: the toolkit hooks main's PLT stub for it,
// through which main calls it, and writes the stub's GOT entry into s_Got.
// When main does not import it, the hook is left out.
#define MODRELAY_RECOMP_INSTALL_IMPORT(Hook, symbol)                                               \
    do {                                                                                           \
        asm volatile(".pushsection .modrelay.imports,\"\",%%progbits\n"                            \
                     ".balign 8\n.quad %c0, %c1, %c2, %c3\n.asciz \"" symbol "\"\n.popsection"      \
                     :: "S"(Hook::s_Slot), "S"(&Hook::Callback),                                    \
                        "S"(&::modrelay::recomp::ImportActive), "S"(&Hook::s_Got));                 \
        asm volatile("" :: "r"(Hook::s_Slot), "r"(&Hook::Callback) : "memory");                     \
    } while (0)

#define _HOOK_RECOMP_NO_POINTER(T)                                                                \
    static_assert(::modrelay::recomp::Unsupported<T>,                                              \
                  "Recompiled games only take hooks at constant main offsets")

namespace exl::hook::impl {

    template<typename Derived>
    class TrampolineHook {
        template<typename T = Derived>
        using CallbackFuncPtr = decltype(&T::Callback);

        public:
        MODRELAY_RECOMP_SLOT;

        template<typename... Args>
        static ALWAYS_INLINE decltype(auto) Orig(Args &&... args) {
            const auto original = reinterpret_cast<CallbackFuncPtr<>>(
                reinterpret_cast<uintptr_t>(s_Slot) + modrelay::recomp::OrigOffset);
            return original(std::forward<Args>(args)...);
        }

        static ALWAYS_INLINE void InstallAtOffset(ptrdiff_t offset) {
            static_assert(!std::is_member_function_pointer_v<CallbackFuncPtr<>>, "Callback method must be static!");
            MODRELAY_RECOMP_RECORD(offset, modrelay::recomp::Function, &Derived::Callback);
            modrelay::recomp::raise(s_Active);
        }

        template<typename T> static void InstallAtFuncPtr(T) { _HOOK_RECOMP_NO_POINTER(T); }
        template<typename T = void> static void InstallAtPtr(uintptr_t) { _HOOK_RECOMP_NO_POINTER(T); }
    };

    // A replacement is a function hook whose callback never calls the original.
    template<typename Derived>
    struct ReplaceHook : TrampolineHook<Derived> {};

    template<typename Derived>
    struct InlineHook {
        template<typename T = Derived>
        using CallbackFuncPtr = decltype(&T::Callback);

        MODRELAY_RECOMP_SLOT;

        template<typename Context>
        static void Entry(Context* context) {
            if (modrelay::recomp::raised(s_Active)) Derived::Callback(context);
        }

        static ALWAYS_INLINE void InstallAtOffset(ptrdiff_t offset) {
            constexpr bool floats = std::is_invocable_v<CallbackFuncPtr<>, InlineFloatCtx*> &&
                !std::is_invocable_v<CallbackFuncPtr<>, InlineCtx*>;
            using Context = std::conditional_t<floats, InlineFloatCtx, InlineCtx>;
            MODRELAY_RECOMP_RECORD(offset, floats ? modrelay::recomp::InlineFloat : modrelay::recomp::Inline,
                                   &Entry<Context>);
            modrelay::recomp::raise(s_Active);
        }

        template<typename T = void> static void InstallAtPtr(uintptr_t) { _HOOK_RECOMP_NO_POINTER(T); }
    };

    // A hook on a function main imports (MODRELAY_RECOMP_INSTALL_IMPORT). It
    // runs from the start, installed or not: Orig calls the function through
    // main's GOT entry, never through the slot.
    template<typename Derived>
    class ImportHook {
        template<typename T = Derived>
        using CallbackFuncPtr = decltype(&T::Callback);

        public:
        MODRELAY_RECOMP_SLOT;
        // main's GOT entry for the function, from main's start (initialized
        // data, which the toolkit rewrites in the module).
        inline static uint64_t s_Got = modrelay::recomp::NoGot;

        template<typename... Args>
        static ALWAYS_INLINE decltype(auto) Orig(Args &&... args) {
            const auto original = *reinterpret_cast<const CallbackFuncPtr<>*>(
                util::modules::GetTargetStart() + s_Got);
            return original(std::forward<Args>(args)...);
        }
    };
}
