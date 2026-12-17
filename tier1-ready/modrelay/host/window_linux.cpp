#include "hub_api.h"
#include "ui/window.hpp"
#include "ui/hub_ui.hpp"
#include <dlfcn.h>
#include <filesystem>
#include <atomic>

extern "C" int OpenHubWindow(void*) {
    static std::atomic<bool> open{false};
    if(open.exchange(true))return 0;
    struct Guard{std::atomic<bool>& flag;~Guard(){flag=false;}}guard{open};
    Dl_info info{};
    if(!dladdr(reinterpret_cast<void*>(&OpenHubWindow),&info)||!info.dli_fname)return 1;
    const auto directory=std::filesystem::path(info.dli_fname).parent_path();
    try{
        modrelay::host::initialize_hub_ui(directory);
        const int result=modrelay::host::run_window(nullptr,
            {L"ModRelayHubWindow",L"ModRelay",1180,850,{540,420}},
            [&](float w,float h){modrelay::host::run_hub_ui(directory,w,h);});
        modrelay::host::close_hub_ui();return result;
    }catch(...){modrelay::host::close_hub_ui();return 1;}
}
