#include "ui/window.hpp"
#include "ui/ui_theme.hpp"
#include <modrelay/config.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <spawn.h>
#include <signal.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
extern char** environ;

namespace {
struct Process{uint32_t pid;std::string name;};
std::vector<Process> processes(){
    std::vector<Process> out;std::error_code error;
    for(const auto& entry:std::filesystem::directory_iterator("/proc",error)){
        const auto id=entry.path().filename().string();uint32_t pid{};
        const auto parsed=std::from_chars(id.data(),id.data()+id.size(),pid);
        if(parsed.ec!=std::errc{}||parsed.ptr!=id.data()+id.size()||pid==static_cast<uint32_t>(getpid()))continue;
        struct stat st{};if(stat(entry.path().c_str(),&st)||st.st_uid!=getuid())continue;
        std::ifstream file(entry.path()/"comm");std::string name;std::getline(file,name);
        if(!name.empty())out.push_back({pid,name});
    }
    std::sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.name<b.name;});return out;
}
uint32_t spawn(const std::vector<std::string>& args){
    if(args.empty())return 0;
    // The Launcher stays the parent: normal Yama permissions allow memory
    // access without changing ptrace_scope or installing privileged helpers.
    std::vector<char*> argv;for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);pid_t child{};
    const int error=posix_spawnp(&child,argv[0],nullptr,nullptr,argv.data(),environ);
    if(error){errno=error;return 0;}
    return static_cast<uint32_t>(child);
}
void help(){std::puts("ModRelay Launcher\n  Launcher [--remote] --pid PID\n  Launcher [--remote] --launch EMULATOR [-- GAME ARGUMENTS...]\n  Launcher --list\nWithout arguments: graphical process picker.\n--remote: RemoteHub.so, the Hub without its window, driven from the game's menu until the emulator ends.\nLinux uses Hub.so to access the emulator buses through process_vm_readv/writev.\nIf attachment is denied by Yama, launch the emulator with --launch.");}
}
int main(int argc,char** argv){
    struct sigaction children{};children.sa_handler=SIG_DFL;children.sa_flags=SA_NOCLDWAIT;
    sigemptyset(&children.sa_mask);sigaction(SIGCHLD,&children,nullptr);
    uint32_t selected=0;std::vector<std::string> launch;
    if(argc==2 && std::string_view(argv[1])=="--help"){help();return 0;}
    // The remote Hub (RemoteHub.so) rather than the Hub's window.
    bool remote=argc>1 && std::string_view(argv[1])=="--remote";
    if(remote){--argc;++argv;if(argc<2){help();return 2;}}
    if(argc==2 && std::string_view(argv[1])=="--list"){
        for(const auto& process:processes())std::printf("%u\t%s\n",process.pid,process.name.c_str());return 0;
    }
    if(argc>1){
        const std::string_view option=argv[1];
        if(option=="--pid" && argc==3){
            const std::string_view id=argv[2];const auto parsed=std::from_chars(id.data(),id.data()+id.size(),selected);
            if(parsed.ec!=std::errc{}||parsed.ptr!=id.data()+id.size()||!selected){help();return 2;}
        }else if(option=="--launch" && argc>=3){
            launch.emplace_back(argv[2]);
            for(int i=3;i<argc;++i)if(i!=3 || std::string_view(argv[i])!="--")launch.emplace_back(argv[i]);
            selected=spawn(launch);if(!selected){perror("launch");return 1;}
            // Avoid attaching during fork's short pre-exec address space.
            usleep(100000);
            if(kill(static_cast<pid_t>(selected),0)!=0){
                std::fprintf(stderr,"The emulator exited during launch.\n");return 1;
            }
        }else{help();return 2;}
    }
    std::error_code error;const auto exe=std::filesystem::read_symlink("/proc/self/exe",error);
    if(error)return 1;
    // Both export the same entry: OpenHubWindow runs the window, or the remote Hub.
    struct Library{void* handle{};bool(*attach)(uint32_t){};int(*window)(void*){};};
    const auto open_hub=[&](bool remote_hub){
        const char* name=remote_hub?"RemoteHub.so":"Hub.so";
        Library hub{dlopen((exe.parent_path()/name).c_str(),RTLD_NOW|RTLD_LOCAL)};
        if(!hub.handle){std::fprintf(stderr,"%s: %s\n",name,dlerror());return hub;}
        hub.attach=reinterpret_cast<bool(*)(uint32_t)>(dlsym(hub.handle,"mr_hub_attach_process"));
        hub.window=reinterpret_cast<int(*)(void*)>(dlsym(hub.handle,"OpenHubWindow"));
        if(!hub.attach||!hub.window){std::fprintf(stderr,"Incompatible %s\n",name);hub.attach=nullptr;}
        return hub;
    };
    const auto run_hub=[&](const Library& hub){
        if(remote)std::puts("Remote Hub running: open the game's multiplayer menu to connect. It stops with the emulator.");
        return hub.window(nullptr);
    };
    if(selected){
        const auto hub=open_hub(remote);
        if(!hub.attach)return 1;
        if(!hub.attach(selected)){
            std::fprintf(stderr,"Cannot access process %u. Launch it with Launcher --launch to satisfy Linux ptrace permissions.\n",selected);return 1;
        }
        return run_hub(hub);
    }
    Library hub;
    // Chosen in the window: the remote Hub, unless the player unticks it.
    remote=true;
    namespace ui=modrelay_ui;
    auto list=processes();std::array<char,4096> emulator{};std::string message;
    bool accepted=false;
    // The remote Hub has no window: it runs beside this one, which says so
    // and closes when the emulator ends.
    std::thread remote_hub;std::atomic<bool> remote_done{false};
    const auto result=modrelay::host::run_window(nullptr,{L"ModRelayLauncher",L"ModRelay · Launcher",820,760,{600,480}},
        [&](float w,float h){
            ui::style(1.35f);ImGui::PushFont(ui::body,ui::s(17));
            ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({w,h});
            ImGui::Begin("##launcher",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove);
            if(accepted && remote){
                if(!remote_hub.joinable())remote_hub=std::thread([&]{run_hub(hub);remote_done=true;});
                ImGui::TextUnformatted("ModRelay");
                ImGui::TextWrapped("Remote Hub running: open the game's multiplayer menu to connect.");
                ImGui::TextWrapped("It stops with the emulator. Closing this window stops it too.");
                ImGui::End();ImGui::PopFont();
                if(remote_done){SDL_Event close{};close.type=SDL_QUIT;SDL_PushEvent(&close);}
                return;
            }
            ImGui::TextUnformatted("ModRelay");ImGui::TextWrapped("Select your emulator, or launch it here to grant the Hub memory access.");
            ImGui::SetNextItemWidth(-1);ImGui::InputTextWithHint("##executable","Emulator executable path",emulator.data(),emulator.size());
            ImGui::Checkbox("Remote Hub, controlled from the game's menu",&remote);
            if(ui::button("Launch emulator",true) && emulator[0]){
                hub=open_hub(remote);
                selected=hub.attach?spawn({emulator.data()}):0;if(selected){usleep(100000);accepted=hub.attach(selected);}
                if(!accepted)message="The emulator could not be started or attached.";
            }
            if(ui::button("Refresh processes"))list=processes();
            if(!message.empty())ImGui::TextWrapped("%s",message.c_str());
            ImGui::BeginChild("processes",{0,-ui::s(70)},ImGuiChildFlags_Borders);
            for(const auto& process:list){
                const auto label=process.name+"  ·  "+std::to_string(process.pid);
                if(ImGui::Selectable(label.c_str(),selected==process.pid))selected=process.pid;
            }
            ImGui::EndChild();
            ImGui::BeginDisabled(!selected);
            if(ui::button("Open Hub",true)){
                hub=open_hub(remote);
                accepted=hub.attach && hub.attach(selected);
                if(!accepted)message="Linux denied memory access. Enter the emulator path above and launch it from ModRelay.";
            }
            ImGui::EndDisabled();
            ImGui::End();ImGui::PopFont();
            if(accepted && !remote){SDL_Event close{};close.type=SDL_QUIT;SDL_PushEvent(&close);}
        });
    if(remote_hub.joinable()){
        // Closed before the emulator ended: the process ends, and the remote Hub with it.
        if(!remote_done){remote_hub.detach();std::_Exit(result);}
        remote_hub.join();
        return result;
    }
    if(result || !accepted)return result;
    // The UI is sequential; no SDL event queue is shared with the emulator.
    return run_hub(hub);
}
