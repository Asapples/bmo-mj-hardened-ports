#pragma once
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <string>
#include "window.hpp"
#ifdef _WIN32
#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>
#else
#include "host_assets.hpp"
#include <SDL.h>
#include <SDL_image.h>
#include <SDL_opengl.h>
#endif
#include <vector>
#include <limits>

// Artwork, typefaces and their licenses are embedded in the DLL.
// This layer owns presentation only. It has no game-memory or transport access.
namespace modrelay_ui {
inline float zoom=1;
inline ImFont *body=nullptr,*display=nullptr;
#ifdef _WIN32
inline ID3D11ShaderResourceView* steam_texture=nullptr;
#else
inline void* steam_texture=nullptr;
#endif
inline ImVec4 ink{.08f,.16f,.14f,1},muted{.29f,.36f,.29f,1};
inline ImVec4 green{.13f,.40f,.32f,1},gold{.66f,.53f,.30f,1};
inline ImU32 color(ImVec4 c){c.w*=ImGui::GetStyle().Alpha;return ImGui::ColorConvertFloat4ToU32(c);}
inline ImVec2 at(ImVec2 p,float x,float y){return {p.x+x*zoom,p.y+y*zoom};}
inline float s(float n){return n*zoom;}
inline float font_size(float n,bool title=false){return s(n*(title?1.f:1.16f));}
inline ImU32 rgba(int r,int g,int b,int a=255){return IM_COL32(r,g,b,static_cast<int>(float(a)*ImGui::GetStyle().Alpha));}
inline void fonts(HMODULE module) {
    auto load=[&](int id,float size)->ImFont* {
#ifdef _WIN32
        auto resource=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
        if(!resource)return nullptr;
        auto data=LockResource(LoadResource(module,resource));
        ImFontConfig config;config.FontDataOwnedByAtlas=false;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data,int(SizeofResource(module,resource)),size,&config);
#else
        (void)module;
        const auto asset=modrelay::host::host_asset(id);
        if(!asset.data)return nullptr;
        ImFontConfig config;config.FontDataOwnedByAtlas=false;
        return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(asset.data),int(asset.size),size,&config);
#endif
    };
    body=load(102,19);display=load(101,30);
    if(!body)body=ImGui::GetIO().Fonts->AddFontDefault();
    if(!display)display=body;
    ImGui::GetIO().FontDefault=body;
}
#ifdef _WIN32
inline bool load_art(HMODULE module,ID3D11Device* device) {
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    bool loaded=[&] {
        using Microsoft::WRL::ComPtr;
        auto resource=FindResourceW(module,MAKEINTRESOURCEW(105),RT_RCDATA);if(!resource)return false;
        auto bytes=static_cast<BYTE*>(LockResource(LoadResource(module,resource)));auto length=SizeofResource(module,resource);
        ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> converter;
        if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
           FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(bytes,length)) ||
           FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder)) ||
           FAILED(decoder->GetFrame(0,&frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
           FAILED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return false;
        UINT width=0,height=0;if(FAILED(converter->GetSize(&width,&height)) || !width || !height || width>2048 || height>2048)return false;
        std::vector<BYTE> pixels(size_t(width)*height*4);
        if(FAILED(converter->CopyPixels(nullptr,width*4,static_cast<UINT>(pixels.size()),pixels.data())))return false;
        D3D11_TEXTURE2D_DESC desc{};desc.Width=width;desc.Height=height;desc.MipLevels=1;desc.ArraySize=1;
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;desc.SampleDesc.Count=1;desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{pixels.data(),width*4,0};ComPtr<ID3D11Texture2D> texture;
        return SUCCEEDED(device->CreateTexture2D(&desc,&data,&texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(),nullptr,&steam_texture));
    }();
    if(SUCCEEDED(com))CoUninitialize();return loaded;
}
inline void cleanup_art(){if(steam_texture){steam_texture->Release();steam_texture=nullptr;}}
#else
inline bool load_art(HMODULE, void*) {
    const auto asset=modrelay::host::host_asset(105);
    SDL_Surface* source=IMG_Load_RW(SDL_RWFromConstMem(asset.data,int(asset.size)),1);
    if(!source)return false;
    SDL_Surface* rgba=SDL_ConvertSurfaceFormat(source,SDL_PIXELFORMAT_RGBA32,0);
    SDL_FreeSurface(source);
    if(!rgba)return false;
    GLuint texture=0;glGenTextures(1,&texture);glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,rgba->w,rgba->h,0,GL_RGBA,GL_UNSIGNED_BYTE,rgba->pixels);
    SDL_FreeSurface(rgba);steam_texture=reinterpret_cast<void*>(static_cast<intptr_t>(texture));
    return texture!=0;
}
inline void cleanup_art(){if(steam_texture){GLuint texture=static_cast<GLuint>(reinterpret_cast<intptr_t>(steam_texture));glDeleteTextures(1,&texture);steam_texture=nullptr;}}
#endif
inline void style(float scale) {
    zoom=scale/1.35f;
    ImGuiStyle st;st.WindowPadding={s(24),s(22)};st.FramePadding={s(13),s(10)};
    st.ItemSpacing={s(12),s(12)};st.ItemInnerSpacing={s(8),s(6)};
    st.WindowBorderSize=0;st.ChildBorderSize=1;st.FrameBorderSize=1;
    st.WindowRounding=0;st.ChildRounding=s(8);st.FrameRounding=s(5);
    st.PopupRounding=s(6);st.ScrollbarRounding=s(5);st.ScrollbarSize=s(9);
    st.GrabRounding=s(4);st.GrabMinSize=s(12);st.TabRounding=s(3);
    st.Colors[ImGuiCol_Text]=ink;st.Colors[ImGuiCol_TextDisabled]=muted;
    st.Colors[ImGuiCol_InputTextCursor]=ink; // ImGui uses a separate caret color.
    st.Colors[ImGuiCol_WindowBg]={.94f,.92f,.87f,1};
    st.Colors[ImGuiCol_ChildBg]={.985f,.974f,.94f,1};
    st.Colors[ImGuiCol_PopupBg]={.99f,.98f,.95f,1};
    st.Colors[ImGuiCol_Border]={.79f,.79f,.71f,.65f};
    st.Colors[ImGuiCol_FrameBg]={.95f,.95f,.91f,1};
    st.Colors[ImGuiCol_FrameBgHovered]={.89f,.94f,.88f,1};
    st.Colors[ImGuiCol_FrameBgActive]={.87f,.93f,.87f,1};
    st.Colors[ImGuiCol_Button]={.88f,.90f,.84f,1};
    st.Colors[ImGuiCol_ButtonHovered]={.79f,.86f,.77f,1};
    st.Colors[ImGuiCol_ButtonActive]={.70f,.80f,.69f,1};
    st.Colors[ImGuiCol_Header]={.84f,.89f,.80f,1};
    st.Colors[ImGuiCol_HeaderHovered]={.78f,.86f,.75f,1};
    st.Colors[ImGuiCol_HeaderActive]={.74f,.84f,.72f,1};
    st.Colors[ImGuiCol_CheckMark]=green;st.Colors[ImGuiCol_SliderGrab]=green;
    st.Colors[ImGuiCol_SliderGrabActive]={.22f,.55f,.42f,1};
    st.Colors[ImGuiCol_Separator]={.78f,.79f,.70f,.6f};
    st.Colors[ImGuiCol_SeparatorHovered]=gold;st.Colors[ImGuiCol_SeparatorActive]=green;
    st.Colors[ImGuiCol_ScrollbarBg]={0,0,0,0};st.Colors[ImGuiCol_ScrollbarGrab]={.56f,.64f,.55f,.5f};
    st.Colors[ImGuiCol_ScrollbarGrabHovered]={.40f,.54f,.43f,.7f};st.Colors[ImGuiCol_ScrollbarGrabActive]=green;
    st.Colors[ImGuiCol_TextSelectedBg]={.32f,.64f,.47f,.25f};
    st.Colors[ImGuiCol_Tab]=st.Colors[ImGuiCol_Button];st.Colors[ImGuiCol_TabHovered]=st.Colors[ImGuiCol_ButtonHovered];
    st.Colors[ImGuiCol_TabSelected]={.76f,.85f,.74f,1};
    st.Colors[ImGuiCol_NavCursor]=gold;
    ImGui::GetStyle()=st;
    ImGui::GetIO().FontGlobalScale=1;
}
inline void text(ImDrawList* d,ImVec2 p,const char* label,float size,ImU32 c,bool title=false,float wrap=0) {
    d->AddText(title?display:body,font_size(size,title),{std::round(p.x),std::round(p.y)},c,label,nullptr,wrap);
}
inline ImVec2 glyph_vertical_bounds(const char* label,float size,bool title=false) {
    auto baked=(title?display:body)->GetFontBaked(font_size(size,title));
    float top=std::numeric_limits<float>::max(),bottom=std::numeric_limits<float>::lowest();
    auto cursor=reinterpret_cast<const unsigned char*>(label);
    while(*cursor) {
        unsigned cp=*cursor++,trailing=0;
        if(cp>=0xf0){cp&=7;trailing=3;}else if(cp>=0xe0){cp&=15;trailing=2;}else if(cp>=0xc0){cp&=31;trailing=1;}
        while(trailing-- && *cursor)cp=(cp<<6)|(*cursor++&63u);
        const auto* glyph=baked->FindGlyph(static_cast<ImWchar>(cp));
        if(glyph && glyph->Visible){top=std::min(top,glyph->Y0);bottom=std::max(bottom,glyph->Y1);}
    }
    return top<=bottom?ImVec2(top,bottom):ImVec2(0,font_size(size,title));
}
inline void centered_text(ImDrawList* d,ImVec2 p,float height,const char* label,float size,ImU32 c,bool title=false,float wrap=0) {
    auto bounds=glyph_vertical_bounds(label,size,title);
    float extra=0;
    if(wrap>0){float fs=font_size(size,title);extra=std::max(0.f,(title?display:body)->CalcTextSizeA(fs,10000,wrap,label).y-fs);}
    p.y+=(height-(bounds.y-bounds.x+extra))*.5f-bounds.x;text(d,p,label,size,c,title,wrap);
}
inline void crest(ImDrawList* d,ImVec2 p,float size,ImU32 c) {
    float w=s(size),h=w*.866f;
    ImVec2 a{p.x,p.y-h*.55f},b{p.x-w*.5f,p.y+h*.45f},e{p.x+w*.5f,p.y+h*.45f};
    ImVec2 ab{(a.x+b.x)*.5f,(a.y+b.y)*.5f},ae{(a.x+e.x)*.5f,(a.y+e.y)*.5f},be{p.x,b.y};
    d->AddTriangleFilled(a,ab,ae,c);d->AddTriangleFilled(ab,b,be,c);d->AddTriangleFilled(ae,be,e,c);
}
enum Icon {Portal,Sliders,Sync,Chat,Compass,Settings,Server,Steam,Clock,Song,Shield,Pulse};
inline void icon(ImDrawList* d,ImVec2 p,Icon type,ImU32 c,float size=20) {
    float z=s(size)/24,th=s(1.6f);
    auto v=[&](float x,float y){return ImVec2(p.x+x*z,p.y+y*z);};
    auto line=[&](float x,float y,float x2,float y2){d->AddLine(v(x,y),v(x2,y2),c,th);};
    if(type==Portal){d->AddRect(v(4,3),v(19,22),c,3*z,0,th);line(9,7,9,19);line(9,7,16,4);d->AddCircleFilled(v(13,13),z,c);}
    if(type==Server){d->AddRect(v(3,3),v(21,10),c,2*z,0,th);d->AddRect(v(3,14),v(21,21),c,2*z,0,th);d->AddCircleFilled(v(17,6.5f),z,c);d->AddCircleFilled(v(17,17.5f),z,c);}
    if(type==Steam && steam_texture)d->AddImage(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(steam_texture)),p,{p.x+s(size),p.y+s(size)},{0,0},{1,1},rgba(255,255,255));
    if(type==Sliders) {
        // Three clean control rails with outlined knobs, all on a 24px grid.
        line(3,5,6,5);line(12,5,21,5);d->AddCircle(v(9,5),3*z,c,20,th);
        line(3,12,12,12);line(18,12,21,12);d->AddCircle(v(15,12),3*z,c,20,th);
        line(3,19,6,19);line(12,19,21,19);d->AddCircle(v(9,19),3*z,c,20,th);
    }
    if(type==Sync) {
        // Open opposing arcs end at their arrowheads; no full circle underneath.
        d->AddBezierCubic(v(3,10),v(4,3),v(15,1),v(21,8),c,th);
        line(16,8,21,8);line(21,8,21,3);
        d->AddBezierCubic(v(21,14),v(20,21),v(9,23),v(3,16),c,th);
        line(3,16,8,16);line(3,16,3,21);
    }
    if(type==Pulse) {
        d->AddRect(v(2,3),v(22,21),c,2.5f*z,0,th);
        line(5,13,8,13);line(8,13,10,8);line(10,8,13,17);line(13,17,16,11);line(16,11,19,11);
    }
    if(type==Chat){d->AddRect(v(2,3),v(22,18),c,4*z,0,th);line(7,18,5,23);line(5,23,13,18);for(int i=0;i<3;i++)d->AddCircleFilled(v(7+i*5.f,10),z,c);}
    if(type==Compass){d->AddCircle(v(12,12),10*z,c,40,th);d->AddTriangleFilled(v(15,5),v(9,12),v(16,15),c);line(9,12,7,19);}
    if(type==Settings){d->AddCircle(v(12,12),7*z,c,32,th);d->AddCircle(v(12,12),2*z,c,16,th);for(int i=0;i<8;i++){float a=i*3.14159265f/4;line(12+std::cos(a)*8,12+std::sin(a)*8,12+std::cos(a)*11,12+std::sin(a)*11);}}
    if(type==Clock){d->AddCircle(v(12,12),9*z,c,32,th);line(12,6,12,12);line(12,12,17,15);}
    if(type==Song){line(8,18,8,5);line(8,5,20,2);line(20,2,20,15);d->AddEllipseFilled(v(5,18),ImVec2(4*z,2.5f*z),c);d->AddEllipseFilled(v(17,15),ImVec2(4*z,2.5f*z),c);}
    if(type==Shield){line(3,4,12,1);line(12,1,21,4);d->AddBezierCubic(v(3,4),v(2,16),v(8,21),v(12,23),c,th);d->AddBezierCubic(v(21,4),v(22,16),v(16,21),v(12,23),c,th);}
}
inline void ornament(ImDrawList* d,ImVec2 p,float width,ImU32 c) {
    float w=s(width);d->AddLine({p.x-w*.5f,p.y},{p.x-s(9),p.y},c,s(.8f));
    d->AddLine({p.x+s(9),p.y},{p.x+w*.5f,p.y},c,s(.8f));
    d->AddQuad(at(p,0,-6),at(p,4,0),at(p,0,6),at(p,-4,0),c,s(1));
}
inline void heading(const char* title,const char* eyebrow=nullptr) {
    if(eyebrow){ImGui::PushStyleColor(ImGuiCol_Text,gold);ImGui::TextUnformatted(eyebrow);ImGui::PopStyleColor();}
    ImGui::PushFont(display,s(29));ImGui::TextUnformatted(title);ImGui::PopFont();ImGui::Dummy({0,s(6)});
}
inline void section(const char* label) {
    ImGui::Spacing();ImGui::PushFont(display,s(20));ImGui::TextUnformatted(label);ImGui::PopFont();ImGui::Spacing();
}
inline void panel(const char* id,float height=0) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{s(22),s(20)});
    ImGui::BeginChild(id,{0,height?s(height):0},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding);
}
inline void end_panel(){ImGui::EndChild();ImGui::PopStyleVar();}
inline bool button(const char* label,bool primary=false,ImVec2 size={0,0}) {
    if(primary){ImGui::PushStyleColor(ImGuiCol_Button,green);ImGui::PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.18f,.49f,.38f,1));ImGui::PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.10f,.33f,.25f,1));ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(.99f,.97f,.9f,1));}
    bool result=ImGui::Button(label,size);if(primary)ImGui::PopStyleColor(4);return result;
}
inline bool toggle(const char* label,bool* value) {
    auto p=ImGui::GetCursorScreenPos();float width=ImGui::GetContentRegionAvail().x,h=s(50);
    bool clicked=ImGui::InvisibleButton(label,{width,h},ImGuiButtonFlags_EnableNav);
    if(clicked)*value=!*value;
    auto d=ImGui::GetWindowDrawList();
    if(ImGui::IsItemHovered() || ImGui::IsItemFocused())d->AddRectFilled(p,{p.x+width,p.y+h},rgba(224,232,216),s(5));
    centered_text(d,at(p,10,0),h,label,16,color(ink),false,width-s(76));
    float x=p.x+width-s(52),y=p.y+(h-s(21))*.5f;
    d->AddRectFilled({x,y},{x+s(36),y+s(21)},*value?color(green):rgba(188,193,177),s(12));
    d->AddCircleFilled({x+s(*value?25.f:11.f),y+s(10.5f)},s(7.5f),rgba(255,252,237),24);
    return clicked;
}
inline bool choice(const char* id,const char* title,const char* subtitle,Icon type,float width) {
    auto p=ImGui::GetCursorScreenPos();bool clicked=ImGui::InvisibleButton(id,{width,s(182)},ImGuiButtonFlags_EnableNav);
    bool hover=ImGui::IsItemHovered() || ImGui::IsItemFocused();auto d=ImGui::GetWindowDrawList();
    d->AddRectFilled(p,{p.x+width,p.y+s(182)},hover?rgba(228,237,220):rgba(251,249,238),s(8));
    d->AddRect(p,{p.x+width,p.y+s(182)},hover?color(green):rgba(203,207,186),s(8),0,s(hover?1.8f:1));
    d->AddCircleFilled(at(p,39,40),s(23),rgba(224,233,213));icon(d,at(p,27,28),type,color(green),24);
    text(d,at(p,22,84),title,25,color(ink),true);text(d,at(p,22,128),subtitle,14,color(muted),false,width-s(62));
    text(d,{p.x+width-s(35),p.y+s(139)},">",20,color(green));return clicked;
}
inline bool check_tile(const char* label,bool* selected,float width) {
    auto p=ImGui::GetCursorScreenPos();bool hit=ImGui::InvisibleButton(label,{width,s(64)},ImGuiButtonFlags_EnableNav);
    if(hit)*selected=!*selected;auto d=ImGui::GetWindowDrawList();
    bool hover=ImGui::IsItemHovered() || ImGui::IsItemFocused();
    d->AddRectFilled(p,{p.x+width,p.y+s(64)},*selected?rgba(222,235,214):hover?rgba(237,240,228):rgba(247,246,235),s(5));
    d->AddRect(p,{p.x+width,p.y+s(64)},*selected?rgba(127,162,128):rgba(216,216,195),s(5));
    auto q=at(p,14,24);d->AddRect(q,at(q,15,15),*selected?color(green):rgba(163,174,150),s(2),0,s(1.3f));
    if(*selected){d->AddLine(at(q,3,7),at(q,6,11),color(green),s(2));d->AddLine(at(q,6,11),at(q,12,4),color(green),s(2));}
    // The catalog description stays present but is typeset as secondary text.
    d->PushClipRect(p,{p.x+width,p.y+s(64)},true);
    std::string name=label;auto split=name.find(" (");
    if(split!=std::string::npos){std::string detail=name.substr(split+2);if(!detail.empty()&&detail.back()==')')detail.pop_back();name.resize(split);text(d,at(p,42,9),name.c_str(),15,color(ink));text(d,at(p,42,33),detail.c_str(),12,color(muted),false,width-s(54));}
    else text(d,at(p,42,21),label,15,color(ink),false,width-s(54));
    d->PopClipRect();return hit;
}
inline void badge(const char* label,bool good=true) {
    auto p=ImGui::GetCursorScreenPos();auto width=body->CalcTextSizeA(font_size(12),10000,0,label).x+s(36);
    auto d=ImGui::GetWindowDrawList();d->AddRectFilled(p,{p.x+width,p.y+s(27)},good?rgba(223,234,213):rgba(236,225,201),s(15));
    d->AddCircleFilled(at(p,12,13.5f),s(3),good?color(green):rgba(173,132,63));centered_text(d,at(p,24,0),s(27),label,12,color(ink));ImGui::Dummy({width,s(27)});
}
inline void metric(const char* label,const char* value,Icon type) {
    auto p=ImGui::GetCursorScreenPos();float width=ImGui::GetContentRegionAvail().x;auto d=ImGui::GetWindowDrawList();
    d->AddRectFilled(p,{p.x+width,p.y+s(98)},rgba(231,235,219),s(6));
    icon(d,{p.x+width-s(36),p.y+s(18)},type,rgba(131,151,113),19);
    text(d,at(p,17,17),label,11,color(muted));text(d,at(p,17,43),value,25,color(ink),true);
    ImGui::Dummy({width,s(98)});
}
inline void landscape(ImDrawList* d,ImVec2 p,float width,float height) {
    float w=width,h=height;
    d->AddRectFilled(p,{p.x+w,p.y+h},rgba(26,60,53),s(8));
    d->PushClipRect(p,{p.x+w,p.y+h},true);
    d->AddCircle({p.x+w-s(122),p.y+s(70)},s(55),rgba(196,175,112,45),64,s(1));
    d->AddCircle({p.x+w-s(122),p.y+s(70)},s(43),rgba(196,175,112,25),64,s(1));
    crest(d,{p.x+w-s(122),p.y+s(66)},39,rgba(223,202,137,210));
    for(int i=0;i<7;i++) {
        float x=p.x+w-s(370)+s(float(i)*63),base=p.y+h;
        d->AddTriangleFilled({x,base},{x+s(78),base-s(60+float(i%3)*13)},{x+s(156),base},rgba(45,83,65,180));
    }
    for(int i=0;i<16;i++) {
        float x=p.x+w-s(450)+s(float(i)*30),base=p.y+h-s(1),t=s(19+float((i*7)%27));
        if(x<p.x+w-s(6) && x>p.x+s(5))d->AddTriangleFilled({x,base-t},{x-s(9),base},{x+s(9),base},rgba(19,44,39,200));
    }
    ornament(d,{p.x+w-s(122),p.y+s(114)},92,rgba(214,190,119,120));
    // Engraved corners echo an adventure-menu frame without texture files.
    for(int i=0;i<2;i++) {
        float x=i?p.x+w-s(12):p.x+s(12),direction=i?-1.f:1.f;
        d->AddLine({x,p.y+s(24)},{x,p.y+s(12)},rgba(214,190,119,90),s(1));
        d->AddLine({x,p.y+s(12)},{x+direction*s(22),p.y+s(12)},rgba(214,190,119,90),s(1));
    }
    d->PopClipRect();
}
inline std::string initial(const std::string& name) {
    if(name.empty())return "?";
    auto c=static_cast<unsigned char>(name[0]);size_t n=c<0x80?1:c<0xe0?2:c<0xf0?3:4;
    return name.substr(0,n);
}
inline void avatar(ImDrawList* d,ImVec2 p,const std::string& name,float radius,bool local=false) {
    d->AddCircleFilled(p,s(radius),local?rgba(207,225,194):rgba(233,225,201),32);
    std::string letter=initial(name);float width=body->CalcTextSizeA(font_size(radius),10000,0,letter.c_str()).x;
    centered_text(d,{p.x-width*.5f,p.y-s(radius)},s(radius*2),letter.c_str(),radius,color(green));
}
}
