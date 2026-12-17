#pragma once
// The module imports nothing: SDK functions are looked up in the symbol tables
// of the game's modules, which rtld has set up before any module starts.
#include <modrelay/switch.hpp>

namespace modrelay::imgui::nx {

inline uintptr_t find_symbol(const char* name) {
    using exl::util::ModuleIndex;
    for (int index = int(ModuleIndex::Start); index < int(ModuleIndex::End); ++index) {
        const auto module = ModuleIndex(index);
        if (!exl::util::HasModule(module) || module == exl::util::mem_layout::s_SelfModuleIdx) continue;
        const exl::util::Mod0* header = exl::util::GetModuleInfo(module).m_Mod;
        auto* runtime = const_cast<rtld::ModuleObject*>(header ? header->GetModuleRuntime() : nullptr);
        if (!runtime || !runtime->dynsym) continue;
        if (const Elf_Sym* symbol = runtime->GetSymbolByName(name); symbol && symbol->st_value)
            return reinterpret_cast<uintptr_t>(runtime->module_base) + symbol->st_value;
    }
    return 0;
}

}
