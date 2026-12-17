#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <cwchar>
#include <filesystem>
#include <string>
#include <vector>
#include "launcher_picker.hpp"

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h):value(h){}
    ~Handle(){ if(value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    operator HANDLE() const { return value; }
};
static uintptr_t module_base(DWORD pid,const wchar_t* name, const std::filesystem::path* expected = nullptr) {
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE|TH32CS_SNAPMODULE32,pid));
    MODULEENTRY32W entry{}; entry.dwSize=sizeof(entry);
    if(Module32FirstW(snapshot,&entry)) do {
        if (_wcsicmp(entry.szModule, name) != 0) continue;
        if (expected) {
            std::error_code error;
            if (!std::filesystem::equivalent(entry.szExePath, *expected, error)) continue;
        }
        return reinterpret_cast<uintptr_t>(entry.modBaseAddr);
    } while(Module32NextW(snapshot,&entry));
    return 0;
}
static DWORD selected_pid;
static HWND menu;
static BOOL CALLBACK find_menu(HWND window,LPARAM) {
    DWORD pid=0; GetWindowThreadProcessId(window,&pid);
    wchar_t cls[128]; GetClassNameW(window,cls,128);
    if(pid==selected_pid && wcscmp(cls,L"ModRelayHubWindow")==0) { menu=window; return FALSE; }
    return TRUE;
}
// Double-clicked, the Launcher has no console and reports errors in a message
// box. Started from a terminal, it writes to that terminal.
static bool console;
static void attach_console() {
    if(!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* stream=nullptr; freopen_s(&stream,"CONOUT$","w",stdout); freopen_s(&stream,"CONOUT$","w",stderr);
    // Accented messages: the console receives UTF-16, so every write below is wide.
    _setmode(_fileno(stdout),_O_U16TEXT); _setmode(_fileno(stderr),_O_U16TEXT);
    console=true;
}
static void report(const wchar_t* text,bool error) {
    if(console) { fwprintf(error?stderr:stdout,L"%ls\n",text); return; }
    MessageBoxW(nullptr,text,L"ModRelay Launcher",MB_OK|(error?MB_ICONERROR:MB_ICONINFORMATION));
}
static int fail(const wchar_t* message) {
    const DWORD code=GetLastError(); wchar_t text[512];
    swprintf(text,512,L"%ls (Windows %lu)",message,code); report(text,true); return 1;
}
// Quote exactly one Windows argv item, including trailing backslashes before a closing quote.
static std::wstring quote_argument(const std::wstring& value) {
    std::wstring out=L"\"";size_t slashes=0;
    for(auto c:value){if(c==L'\\'){++slashes;continue;}
        if(c==L'\"'){out.append(slashes*2+1,L'\\');out+=c;}
        else{out.append(slashes,L'\\');out+=c;}slashes=0;
    }
    out.append(slashes*2,L'\\');out+=L'\"';return out;
}
static const wchar_t usage[]=L"Usage: Launcher.exe [--remote] [--pid PID] ou [--remote] --launch CHEMIN -- [arguments émulateur]\n"
    L"Sans argument : ouvre le sélecteur de processus.\n--pid : processus Windows x64 quelconque, sans filtre de nom.\n"
    L"--remote : charge RemoteHub.dll, le Hub sans fenêtre, piloté depuis le menu du jeu.";
int wmain(int argc,wchar_t** argv) {
    attach_console();
    std::wstring launch;int first_argument=argc;bool remote=false;
    for(int i=1;i<argc;i++) {
        if(argc==2 && (wcscmp(argv[i],L"--help")==0 || wcscmp(argv[i],L"-h")==0)) {
            report(usage,false);return 0;
        }
        uint32_t pid=0;
        if(wcscmp(argv[i],L"--remote")==0 && !remote && launch.empty()) {
            remote=true;
        } else if(wcscmp(argv[i],L"--pid")==0 && !selected_pid && launch.empty() && i+1<argc && multiplayer::injector::parse_pid(argv[i+1],pid)) {
            selected_pid=pid;++i;
        } else if(wcscmp(argv[i],L"--launch")==0 && !selected_pid && launch.empty() && i+1<argc) {
            launch=argv[++i];
            if(i+1<argc && wcscmp(argv[i+1],L"--")==0){first_argument=i+2;break;}
        } else { report((std::wstring(usage)+L"\nPID attendu : entier décimal non nul sur 32 bits.").c_str(),true); return 2; }
    }
    if(!launch.empty()) {
        auto application=std::filesystem::absolute(launch);
        wchar_t self[32768];GetModuleFileNameW(nullptr,self,32768);
        if(!std::filesystem::is_regular_file(application) ||
           !std::filesystem::is_regular_file(std::filesystem::path(self).parent_path()/(remote?L"RemoteHub.dll":L"Hub.dll")))
            return fail(remote?L"Programme ou RemoteHub.dll introuvable":L"Programme ou Hub.dll introuvable");
        std::wstring command=quote_argument(application.wstring());
        for(int i=first_argument;i<argc;i++){command+=L' ';command+=quote_argument(argv[i]);}
        STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION child{};
        if(!CreateProcessW(application.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,application.parent_path().c_str(),&startup,&child))
            return fail(L"Lancement du programme impossible");
        Handle child_process(child.hProcess),child_thread(child.hThread);selected_pid=child.dwProcessId;
        if(console) wprintf(L"Programme lancé (PID %lu).\n",selected_pid);
        WaitForInputIdle(child_process,10000);
        // Console frontends may not expose an input queue; wait for their loader module as well.
        for(int i=0;i<100 && !module_base(selected_pid,L"kernel32.dll");i++) {
            if(WaitForSingleObject(child_process,100)==WAIT_OBJECT_0)return fail(L"Le programme s'est terminé avant l'injection");
        }
    }
    // Chosen in the window: the remote Hub, unless the player unticks it.
    if(!selected_pid){remote=true;selected_pid=pick_process(remote);}
    if(!selected_pid) return 0;
    Handle process(OpenProcess(PROCESS_CREATE_THREAD|PROCESS_QUERY_INFORMATION|PROCESS_VM_OPERATION|
                               PROCESS_VM_WRITE|PROCESS_VM_READ,FALSE,selected_pid));
    if(!process.value) return fail(L"Ouverture du processus cible impossible");
    USHORT machine=0,native_machine=0;
    using QueryMachine=BOOL (WINAPI *)(HANDLE,USHORT*,USHORT*);
    auto query_machine=reinterpret_cast<QueryMachine>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"IsWow64Process2"));
    if(query_machine) {
        if(!query_machine(process,&machine,&native_machine))return fail(L"Lecture de l'architecture impossible");
        if((machine==IMAGE_FILE_MACHINE_UNKNOWN?native_machine:machine)!=IMAGE_FILE_MACHINE_AMD64) {
            report(L"Processus cible x64 (AMD64) requis pour Hub.dll.",true);return 1;
        }
    } else {
        BOOL wow=FALSE;if(!IsWow64Process(process,&wow))return fail(L"Lecture de l'architecture impossible");
        if(wow){report(L"Processus cible x64 requis pour Hub.dll.",true);return 1;}
    }
    // The Hub with its window, or the remote Hub (RemoteHub.dll): one of them per process.
    const wchar_t* name=remote?L"RemoteHub.dll":L"Hub.dll";
    const wchar_t* other=remote?L"Hub.dll":L"RemoteHub.dll";
    wchar_t executable[32768]; GetModuleFileNameW(nullptr,executable,32768);
    auto dll=std::filesystem::path(executable).parent_path()/name;
    if(!std::filesystem::exists(dll)) return fail(remote?L"RemoteHub.dll introuvable à côté de l'injecteur":L"Hub.dll introuvable à côté de l'injecteur");
    if(module_base(selected_pid,other)) {
        report(remote?L"Le Hub classique (Hub.dll) est déjà chargé dans ce processus : le Hub à distance ne peut pas s'y ajouter.":
                      L"Le Hub à distance (RemoteHub.dll) est déjà chargé dans ce processus : pilotez-le depuis le menu du jeu.",true);
        return 1;
    }
    uintptr_t loaded=module_base(selected_pid,name, &dll);
    if (!loaded && module_base(selected_pid,name))
        return fail(remote?L"Une autre version de RemoteHub.dll est déjà chargée dans le processus":L"Une autre version de Hub.dll est déjà chargée dans le processus");
    if(!loaded) {
        auto local_loader=GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"LoadLibraryW");
        HMODULE owner=nullptr;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(local_loader),&owner)) return fail(L"Résolution du loader impossible");
        wchar_t owner_path[32768]; GetModuleFileNameW(owner,owner_path,32768);
        auto remote_owner=module_base(selected_pid,std::filesystem::path(owner_path).filename().c_str());
        if(!remote_owner) return fail(L"Module Windows distant introuvable");
        auto remote_loader=remote_owner+(reinterpret_cast<uintptr_t>(local_loader)-reinterpret_cast<uintptr_t>(owner));
        std::wstring path=dll.wstring(); size_t size=(path.size()+1)*sizeof(wchar_t);
        void* remote=VirtualAllocEx(process,nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!remote) return fail(L"Allocation du chemin impossible");
        SIZE_T done=0;
        if(!WriteProcessMemory(process,remote,path.c_str(),size,&done) || done!=size) {
            VirtualFreeEx(process,remote,0,MEM_RELEASE); return fail(L"Écriture du chemin impossible");
        }
        Handle thread(CreateRemoteThread(process,nullptr,0,reinterpret_cast<LPTHREAD_START_ROUTINE>(remote_loader),remote,0,nullptr));
        if(!thread.value) { VirtualFreeEx(process,remote,0,MEM_RELEASE); return fail(L"Chargement de la DLL impossible"); }
        if(WaitForSingleObject(thread,10000)!=WAIT_OBJECT_0) {
            // Path must stay alive while the loader may still be running.
            return fail(L"Le chargement n'a pas terminé en 10 secondes");
        }
        VirtualFreeEx(process,remote,0,MEM_RELEASE);
        DWORD loader_result=0; GetExitCodeThread(thread,&loader_result);
        for(int retry=0;retry<30 && !loaded;retry++) {
            loaded=module_base(selected_pid,name, &dll);
            if(!loaded) Sleep(100);
        }
        if(!loaded && console) wprintf(L"Résultat de LoadLibrary distant : 0x%08lX\n",loader_result);
        if(!loaded) return fail(L"La DLL n'a pas été chargée");
    }
    if(!remote) EnumWindows(find_menu,0);
    // The remote Hub has no window: its entry starts it, once.
    if(!menu) {
        HMODULE local=LoadLibraryExW(dll.c_str(),nullptr,DONT_RESOLVE_DLL_REFERENCES);
        if(!local) return fail(L"Lecture des exports impossible");
        auto function=GetProcAddress(local,"OpenHubWindow");
        uintptr_t offset=reinterpret_cast<uintptr_t>(function)-reinterpret_cast<uintptr_t>(local);
        FreeLibrary(local);
        if(!function) return fail(L"Export OpenHubWindow absent");
        Handle thread(CreateRemoteThread(process,nullptr,0,reinterpret_cast<LPTHREAD_START_ROUTINE>(loaded+offset),nullptr,0,nullptr));
        if(!thread.value) return fail(L"Réouverture du menu impossible");
        DWORD result = 0;
        if (WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0 ||
            !GetExitCodeThread(thread, &result) || result)
            return fail(L"Initialisation du Hub impossible");
        if(remote) {
            report(L"Hub à distance chargé : ouvrez le menu multijoueur du jeu pour vous connecter.",false);
            return 0;
        }
        for(int i=0;i<30;i++) { EnumWindows(find_menu,0); if(menu) break; Sleep(100); }
    }
    if(!menu) return fail(L"Fenêtre du Hub introuvable");
    ShowWindow(menu,SW_RESTORE); SetForegroundWindow(menu);
    if(console) wprintf(L"DLL chargée dans le processus PID %lu. Menu disponible.\n",selected_pid);

    return 0;
}

