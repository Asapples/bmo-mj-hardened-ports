// Module layout for recompiled games (MODRELAY_RECOMP), in place of exlaunch's
// mem_layout.cpp. The recomp toolkit writes the table below when it applies the
// patch, from the load addresses the recompiler chose: no svcQueryMemory.
#include <lib/util/sys/mem_layout.hpp>
#include <modrelay/switch.hpp>

extern "C" {
    extern char __module_start;
    extern const uint32_t __modrelay_slots_start[], __modrelay_slots_end[];
}

namespace modrelay::recomp {
    constexpr uint64_t LayoutMagic = 0x54554f59414c524dull; // "MRLAYOUT"
    constexpr int ModuleCount = static_cast<int>(exl::util::ModuleIndex::End);

    struct LayoutModule {
        int64_t start; // From this module's start.
        uint64_t text_size, rodata_offset, rodata_size, data_offset, data_size;
    };
    struct Layout {
        uint64_t magic;
        uint32_t version, count;
        LayoutModule modules[ModuleCount];
    };
    static_assert(sizeof(Layout) == 16 + 48 * ModuleCount, "Layout must match modrelay_recomp/switch.py");
}

extern "C" {
    __attribute__((section(".data.modrelay_layout"), used, visibility("hidden")))
    modrelay::recomp::Layout modrelay_recomp_layout = {};
}

namespace exl::util {

    #if defined EXL_AS_MODULE
    namespace mem_layout {
        ModuleIndex s_SelfModuleIdx = ModuleIndex::End;
    }
    #endif

    namespace impl::mem_layout {
        std::array<ModuleInfo, static_cast<int>(ModuleIndex::End)> s_ModuleInfos;
        std::bitset<static_cast<int>(ModuleIndex::End)> s_ModuleBitset;
    }

    void impl::InitMemLayout() {
        using namespace modrelay::recomp;
        const auto& layout = modrelay_recomp_layout;
        if (layout.magic != LayoutMagic || layout.version != 1 || layout.count != ModuleCount)
            modrelay::platform::abort("ModRelay recomp: the patch was not applied to this module");
        const uintptr_t self = reinterpret_cast<uintptr_t>(&__module_start);
        for (int i = 0; i < ModuleCount; ++i) {
            const LayoutModule& entry = layout.modules[i];
            if (!entry.text_size) continue;
            ModuleInfo info{};
            const uintptr_t start = self + entry.start;
            info.m_Text = Range(start, entry.text_size);
            info.m_Rodata = Range(start + entry.rodata_offset, entry.rodata_size);
            info.m_Data = Range(start + entry.data_offset, entry.data_size);
            info.m_Total = Range(start, entry.data_offset + entry.data_size);
            info.m_Mod = reinterpret_cast<const Mod0*>(start + reinterpret_cast<const uint32_t*>(start)[1]);
            impl::mem_layout::s_ModuleInfos[i] = info;
            impl::mem_layout::s_ModuleBitset[i] = true;
            #if defined EXL_AS_MODULE
            if (start == self) util::mem_layout::s_SelfModuleIdx = static_cast<ModuleIndex>(i);
            #endif
        }
        if (!HasModule(ModuleIndex::Main))
            modrelay::platform::abort("ModRelay recomp: main is missing from the module layout");
    }
}

namespace {
    // Slot layout: see backends/recomp/modrelay_recomp/switch.py.
    constexpr size_t SlotWords = 32, OriginalsAt = 28, SiteAt = 31;

    int64_t sign(uint64_t value, unsigned bits) { return int64_t(value << (64 - bits)) >> (64 - bits); }

    const uint32_t* slot_at(uintptr_t target, uint32_t site) {
        const auto* slot = reinterpret_cast<const uint32_t*>(target);
        if (target & 15 || slot < __modrelay_slots_start || slot + SlotWords > __modrelay_slots_end) return nullptr;
        return slot[SiteAt] == site ? slot : nullptr;
    }

    // The slot a hook entry at `site` branches to: one B, or adrp/add/br x17.
    const uint32_t* hooked(uintptr_t site, const exl::util::Range& text, unsigned& words) {
        const auto* code = reinterpret_cast<const uint32_t*>(site);
        const uint32_t offset = uint32_t(site - text.m_Start);
        if ((code[0] & 0xfc000000u) == 0x14000000u) {
            words = 1;
            return slot_at(site + sign(code[0] & 0x3ffffff, 26) * 4, offset);
        }
        if (text.GetEnd() - site < 12 || (code[0] & 0x9f00001fu) != 0x90000011u ||
            (code[1] & 0xffc003ffu) != 0x91000231u || code[2] != 0xd61f0220u)
            return nullptr;
        words = 3;
        const int64_t page = sign(((code[0] >> 5) & 0x7ffff) << 2 | ((code[0] >> 29) & 3), 21);
        return slot_at((site & ~uintptr_t(0xfff)) + (page << 12) + ((code[1] >> 10) & 0xfff), offset);
    }
}

namespace modrelay::recomp {
    // main holds a branch to our slot where a hook was placed. The slot keeps
    // the instructions it replaced, so guards still see the game's code.
    void restore_hooked(uintptr_t address, void* bytes, size_t size) {
        auto* out = static_cast<uint8_t*>(bytes);
        const auto& text = exl::util::GetMainModuleInfo().m_Text;
        for (uintptr_t word = address & ~uintptr_t(3); word < address + size; word += 4) {
            for (unsigned index = 0; index < 3; ++index) {
                const uintptr_t site = word - 4 * index;
                unsigned words = 0;
                if (site < text.m_Start || !text.InRange(word)) continue;
                const uint32_t* slot = hooked(site, text, words);
                if (!slot || index >= words) continue;
                const uint32_t original = slot[OriginalsAt + index];
                for (unsigned byte = 0; byte < 4; ++byte)
                    if (word + byte >= address && word + byte < address + size)
                        out[word + byte - address] = uint8_t(original >> (8 * byte));
                break;
            }
        }
    }
}
