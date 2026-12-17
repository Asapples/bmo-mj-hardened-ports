#include "window.hpp"
#include "ui_theme.hpp"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_opengl3.h"
#include <SDL.h>
#include <SDL_opengl.h>
#include <chrono>
#include <cstdlib>
#include <codecvt>
#include <locale>
#include <stdexcept>
#include <vector>
#include <cmath>

namespace { SDL_AudioDeviceID notification_audio{}; }
void modrelay::host::notification_sound() {
    if(!notification_audio){
        if(SDL_InitSubSystem(SDL_INIT_AUDIO))return;
        SDL_AudioSpec wanted{};wanted.freq=44100;wanted.format=AUDIO_F32SYS;wanted.channels=1;wanted.samples=512;
        notification_audio=SDL_OpenAudioDevice(nullptr,0,&wanted,nullptr,0);
        if(!notification_audio)return;
    }
    if(SDL_GetQueuedAudioSize(notification_audio))return;
    std::vector<float> samples(3528);
    for(size_t i=0;i<samples.size();++i){
        const float envelope=std::sin(3.14159265f*float(i)/float(samples.size()));
        samples[i]=.12f*envelope*std::sin(6.2831853f*880.f*float(i)/44100.f);
    }
    SDL_QueueAudio(notification_audio,samples.data(),samples.size()*sizeof(float));SDL_PauseAudioDevice(notification_audio,0);
}

int modrelay::host::run_window(HMODULE module,const WindowOptions& options,
                              const std::function<void(float,float)>& draw) {
    if(SDL_InitSubSystem(SDL_INIT_VIDEO|SDL_INIT_TIMER)!=0)return 1;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    const auto title=std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.to_bytes(options.title);
    SDL_Window* window=SDL_CreateWindow(title.c_str(),SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
        options.width,options.height,SDL_WINDOW_OPENGL|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI);
    if(!window){SDL_QuitSubSystem(SDL_INIT_VIDEO|SDL_INIT_TIMER);return 1;}
    SDL_SetWindowMinimumSize(window,options.minimum.x,options.minimum.y);
    SDL_GLContext context=SDL_GL_CreateContext(window);
    if(!context){SDL_DestroyWindow(window);SDL_QuitSubSystem(SDL_INIT_VIDEO|SDL_INIT_TIMER);return 1;}
    SDL_GL_MakeCurrent(window,context);SDL_GL_SetSwapInterval(1);
    IMGUI_CHECKVERSION();ImGui::CreateContext();
    ImGui::GetIO().IniFilename=nullptr;
    ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    modrelay_ui::fonts(module);modrelay_ui::load_art(module,nullptr);
    const bool platform=ImGui_ImplSDL2_InitForOpenGL(window,context);
    const bool renderer=platform && ImGui_ImplOpenGL3_Init("#version 130");
    int result=renderer?0:1;
    const char* smoke=std::getenv("MODRELAY_UI_TEST_FRAMES");
    unsigned frames=0,limit=smoke?static_cast<unsigned>(std::strtoul(smoke,nullptr,10)):0;
    try{
        bool running=renderer;
        while(running){
            SDL_Event event;
            while(SDL_PollEvent(&event)){
                ImGui_ImplSDL2_ProcessEvent(&event);
                if(event.type==SDL_QUIT || (event.type==SDL_WINDOWEVENT &&
                   event.window.event==SDL_WINDOWEVENT_CLOSE && event.window.windowID==SDL_GetWindowID(window)))running=false;
            }
            if(!running)break;
            if(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED){SDL_Delay(50);continue;}
            ImGui_ImplOpenGL3_NewFrame();ImGui_ImplSDL2_NewFrame();ImGui::NewFrame();
            const auto size=ImGui::GetIO().DisplaySize;draw(size.x,size.y);ImGui::Render();
            int width,height;SDL_GL_GetDrawableSize(window,&width,&height);
            glViewport(0,0,width,height);glClearColor(.94f,.92f,.87f,1);glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());SDL_GL_SwapWindow(window);
            if(limit && ++frames>=limit)running=false;
            // Vsync can be unavailable on headless/remote displays.
            SDL_Delay(5);
        }
    }catch(...){result=1;}
    ImGui::DestroyPlatformWindows();
    if(renderer)ImGui_ImplOpenGL3_Shutdown();
    if(platform)ImGui_ImplSDL2_Shutdown();
    modrelay_ui::cleanup_art();ImGui::DestroyContext();
    modrelay_ui::body=modrelay_ui::display=nullptr;
    if(notification_audio){SDL_CloseAudioDevice(notification_audio);notification_audio=0;SDL_QuitSubSystem(SDL_INIT_AUDIO);}
    SDL_GL_DeleteContext(context);SDL_DestroyWindow(window);SDL_QuitSubSystem(SDL_INIT_VIDEO|SDL_INIT_TIMER);
    return result;
}
