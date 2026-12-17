#pragma once
#include <modrelay/switch.hpp>

namespace modrelay::switch_native {
#ifdef MODRELAY_RECOMP
// What main's import of this name was bound to, or 0. A recompilation links the
// game itself and may bind an SDK function to its own implementation: the
// module then calls what the game calls, not the SDK's original code.
inline uintptr_t main_import(const char* name) {
    constexpr auto main = exl::util::ModuleIndex::Main;
    if (!exl::util::HasModule(main)) return 0;
    const auto* module = exl::reloc::impl::GetModuleRuntime(main);
    if (!module->is_rela) return 0;
    const auto base = reinterpret_cast<uintptr_t>(module->module_base);
    const struct { const Elf_Rela* entries; size_t bytes; } tables[] = {
        {module->rela_or_rel_plt.rela, module->rela_or_rel_plt_size},
        {module->rela_or_rel.rela, module->rela_dyn_size},
    };
    for (const auto& table : tables) {
        for (size_t i = 0; table.entries && i < table.bytes / sizeof(Elf_Rela); ++i) {
            const auto& entry = table.entries[i];
            const auto type = ELF64_R_TYPE(entry.r_info);
            if (type != R_AARCH64_JUMP_SLOT && type != R_AARCH64_GLOB_DAT) continue;
            const auto& symbol = module->dynsym[ELF64_R_SYM(entry.r_info)];
            if (std::strcmp(module->dynstr + symbol.st_name, name)) continue;
            return *reinterpret_cast<const uintptr_t*>(base + entry.r_offset);
        }
    }
    return 0;
}
#endif

template<class Function>
Function sdk_symbol(const char* name) {
#ifdef MODRELAY_RECOMP
    if (const auto bound = main_import(name)) return reinterpret_cast<Function>(bound);
#endif
    constexpr auto sdk = exl::util::ModuleIndex::Sdk;
    if (!exl::util::HasModule(sdk)) return nullptr;
    const auto* symbol = exl::reloc::GetSymbol(sdk, name);
    if (!symbol) return nullptr;
    const auto& module = exl::util::GetModuleInfo(sdk);
    const auto address = module.m_Total.m_Start + symbol->st_value;
    return module.m_Text.InRange(address) ? reinterpret_cast<Function>(address) : nullptr;
}
}
