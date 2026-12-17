// ImGui on 3DS: the SDK's context, drawn by the GPU on the bottom screen.
//
// The game builds each frame as an nngx command list: blocks of GPU commands
// and requests between them, one of which copies the bottom screen's colour
// buffer to the screen. ImGui either draws at frame end then repeats this
// copy, or inserts its drawing before the native copy for games which reuse
// the target for subsequent passes. Register sequences follow
// citro3d's (zlib licence); the state ImGui sets is the whole state it uses,
// and the game is told to send its own again afterwards.
#include <imgui/context.hpp>
#include <imgui/memory.hpp>
#include <modrelay/imgui.hpp>
#include <modrelay/extra_pad.h>
#include <modrelay/imgui_3ds.h>
#include <modrelay/native.h>
#include <math.h>
#include <string.h>
#include <sys/reent.h>

extern "C" {
#include <3ds/result.h>
#include <3ds/svc.h>
#include <3ds/gpu/enums.h>
#include <3ds/gpu/gpu.h>
#include <3ds/gpu/registers.h>
#include <3ds/gpu/shaderProgram.h>
#include <3ds/gpu/shbin.h>
#include <3ds/ipc.h>
#include "service.h"
}

#include "imgui_shader.h"  // kImguiShader: imgui.v.pica, built by picasso

namespace {

namespace imgui = modrelay::imgui;

// The screen ImGui sees, and the colour buffer, which is the screen turned a
// quarter: 240 pixels wide, 320 high.
constexpr int Width = 320, Height = 240;
constexpr float TicksPerSecond = 268111856.f;
// Words of PICA commands one frame may use.
constexpr size_t CommandWords = 0x4000;
// Per frame in flight: vertices and indices (the GPU runs a frame behind).
// A full-screen page of the game's Hub takes about 3,000 vertices; the font
// atlas (512x128 for the Hub's sizes) keeps what is left of 0x60000 bytes.
constexpr size_t VertexBytes = 0x18000, IndexBytes = 0x6000;
constexpr size_t FrameBytes = VertexBytes + IndexBytes;
// Attribute and index buffers are addressed from VRAM's start.
constexpr uint32_t BufferBase = 0x18000000;

// nngx's command list: its requests, and the transfer request's fields.
struct CommandList {
    uint32_t state, buffer, capacity, used, unknown, split;
    uint8_t* requests;
    uint32_t requestCapacity, requestCount;
};
struct Request {  // 0x1c bytes
    uint8_t type, flags[3];
    uint32_t source, destination, inputSize, outputSize, mode, reserved;
};
static_assert(sizeof(Request) == 0x1c);
enum { RequestTransfer = 3 };

mr_imgui_3ds_setup g_setup;
bool g_failed;
uint64_t g_lastTick;
// ir:rst's shared memory: ZL, ZR and the C-stick of a New 3DS (or a Circle
// Pad Pro), which nn::hid's does not have.
const volatile uint32_t* g_extraPad;

// Linear memory, physically contiguous for the GPU: the font, then two sets
// of vertices and indices.
uint8_t* g_gpu;
size_t g_fontBytes;
unsigned g_frame;
uint32_t* g_commands;
// The last recorded drawing, which a frame without new input sends again.
struct Recorded {
    bool valid, reused;
    uint32_t colour, stride, used;
    uint32_t buttons;
    bool touching;
    float touch[2];
};
Recorded g_recorded;

DVLB_s* g_dvlb;
shaderProgram_s g_program;
int g_projection;

struct Font {
    ImTextureData* data;
    uint8_t* pixels;
    int width, height;
};
Font g_font;

uint32_t physical(const void* pointer) {
    const uint32_t address = uint32_t(uintptr_t(pointer));
    if (address >= 0x14000000 && address < 0x1c000000) return address + 0x0c000000;  // linear heap
    if (address >= 0x30000000 && address < 0x40000000) return address - 0x10000000;  // New 3DS linear heap
    if (address >= 0x1f000000 && address < 0x1f600000) return address - 0x07000000;  // VRAM
    return 0;
}

void flush(const void* pointer, size_t size) {
    mr_3ds_flush_data_cache(g_setup.gsp_handle, uint32_t(uintptr_t(pointer)), uint32_t(size));
}

bool zone(void** base, size_t* size) {
    *base = g_setup.zone;
    *size = g_setup.zone_size;
    return g_setup.zone != nullptr;
}

// nn::hid's shared memory: pad states from word 10, touch states from word 50.
imgui::input::Sample read_input() {
    imgui::input::Sample sample{};
    const volatile uint32_t* hid = reinterpret_cast<const volatile uint32_t*>(g_setup.hid_memory);
    if (!hid) return sample;
    if (const uint32_t index = hid[4]; index < 8) {
        const uint32_t held = hid[10 + index * 4];
        const uint32_t circle = hid[10 + index * 4 + 3];
        struct Map { uint32_t key, button; };
        constexpr Map keys[] = {
            {1u << 0, imgui::ButtonA},     {1u << 1, imgui::ButtonB},      {1u << 2, imgui::ButtonMinus},
            {1u << 3, imgui::ButtonPlus},  {1u << 4, imgui::ButtonRight},  {1u << 5, imgui::ButtonLeft},
            {1u << 6, imgui::ButtonUp},    {1u << 7, imgui::ButtonDown},   {1u << 8, imgui::ButtonR},
            {1u << 9, imgui::ButtonL},     {1u << 10, imgui::ButtonX},     {1u << 11, imgui::ButtonY},
            {1u << 14, imgui::ButtonZL},   {1u << 15, imgui::ButtonZR},
        };
        for (const Map& map : keys)
            if (held & map.key) sample.buttons |= map.button;
        // The circle pad reaches about 156 each way.
        const float x = float(int16_t(circle & 0xffff)) / 156.f, y = float(int16_t(circle >> 16)) / 156.f;
        sample.stickL[0] = x < -1.f ? -1.f : x > 1.f ? 1.f : x;
        sample.stickL[1] = y < -1.f ? -1.f : y > 1.f ? 1.f : y;
    }
    if (const volatile uint32_t* extra = g_extraPad; extra && extra[4] < 8) {
        const uint32_t index = extra[4];
        const uint32_t held = extra[6 + index * 4];
        const uint32_t stick = extra[6 + index * 4 + 3];
        if (held & (1u << 14)) sample.buttons |= imgui::ButtonZL;
        if (held & (1u << 15)) sample.buttons |= imgui::ButtonZR;
        // The C-stick also reaches about 156 each way.
        const float x = float(int16_t(stick & 0xffff)) / 156.f, y = float(int16_t(stick >> 16)) / 156.f;
        sample.stickR[0] = x < -1.f ? -1.f : x > 1.f ? 1.f : x;
        sample.stickR[1] = y < -1.f ? -1.f : y > 1.f ? 1.f : y;
    }
    if (const uint32_t index = hid[46]; index < 8) {
        const uint32_t position = hid[50 + index * 2];
        if (hid[51 + index * 2] & 1) {
            sample.touching = true;
            sample.touch[0] = float(position & 0xffff) / Width;
            sample.touch[1] = float(position >> 16) / Height;
        }
    }
    return sample;
}

// The font atlas, one byte of coverage per texel, in the GPU's layout: 8x8
// tiles in Morton order, rows from the bottom.
void upload_font(ImTextureData* data) {
    const int width = data->Width, height = data->Height;
    if (width < 8 || height < 8 || width > 1024 || height > 1024 || (width & (width - 1)) ||
        (height & (height - 1)) || size_t(width) * height > g_fontBytes || data->Format != ImTextureFormat_Alpha8) {
        g_font = {};
        return;
    }
    const uint8_t* source = static_cast<const uint8_t*>(data->Pixels);
    for (int y = 0; y < height; ++y) {
        const int row = height - 1 - y;
        for (int x = 0; x < width; ++x) {
            const unsigned morton = (x & 1) | ((row & 1) << 1) | ((x & 2) << 1) | ((row & 2) << 2) |
                                    ((x & 4) << 2) | ((row & 4) << 3);
            g_gpu[((row >> 3) * (width >> 3) + (x >> 3)) * 64 + morton] = source[y * width + x];
        }
    }
    flush(g_gpu, size_t(width) * height);
    g_font = {data, g_gpu, width, height};
}

void update_textures(ImDrawData* draw) {
    if (!draw->Textures) return;
    for (ImTextureData* data : *draw->Textures) {
        if (data->Status == ImTextureStatus_WantCreate || data->Status == ImTextureStatus_WantUpdates) {
            upload_font(data);
            data->SetTexID(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(data)));
            data->SetStatus(ImTextureStatus_OK);
        } else if (data->Status == ImTextureStatus_WantDestroy && data->UnusedFrames > 0) {
            if (g_font.data == data) g_font = {};
            data->SetTexID(ImTextureID_Invalid);
            data->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

// The bottom screen's transfer. Some games render into a larger, padded
// surface (MM uses 512x400) and copy its 240x320 corner to the display.
const Request* bottom_transfer(const CommandList* list) {
    const Request* found = nullptr;
    for (uint32_t i = 0; i < list->requestCount; ++i) {
        const Request* request = reinterpret_cast<const Request*>(list->requests + i * sizeof(Request));
        if (request->type == RequestTransfer && request->outputSize == (320u << 16 | 240u) &&
            (request->inputSize & 0xffff) >= 240 && (request->inputSize >> 16) >= 320 &&
            (request->inputSize & 0xffff) <= 1024 && (request->inputSize >> 16) <= 1024)
            found = request;
    }
    return found;
}

// The state ImGui draws with, written whole.
void bind_state(uint32_t colour, const void* vertices, uint32_t targetStride) {
    // Frame buffer: the bottom screen's colour buffer, no depth.
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_INVALIDATE, 1);
    // Keep the native row stride, but describe only the displayed 320 rows.
    // The transfer's input height may include unused rows (400 in MM).
    // With the flipped framebuffer, using that storage height here moves
    // the viewport relative to the scissor and to the touchscreen by 80 px.
    u32 frame[3] = {0, colour >> 3, 0x01000000 | (u32(Width - 1) << 12) | targetStride};
    GPUCMD_AddIncrementalWrites(GPUREG_DEPTHBUFFER_LOC, frame, 3);
    GPUCMD_AddWrite(GPUREG_RENDERBUF_DIM, frame[2]);
    GPUCMD_AddWrite(GPUREG_DEPTHBUFFER_FORMAT, 0);
    GPUCMD_AddWrite(GPUREG_COLORBUFFER_FORMAT, 2 | (GPU_RB_RGBA8 << 16));
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_BLOCK32, 0);
    u32 masks[4] = {0xf, 0xf, 0, 0};
    GPUCMD_AddIncrementalWrites(GPUREG_COLORBUFFER_READ, masks, 4);

    u32 viewport[4] = {f32tof24(Height / 2.f), f32tof31(2.f / Height) << 1, f32tof24(Width / 2.f),
                       f32tof31(2.f / Width) << 1};
    GPUCMD_AddIncrementalWrites(GPUREG_VIEWPORT_WIDTH, viewport, 4);
    GPUCMD_AddWrite(GPUREG_VIEWPORT_XY, 0);

    shaderProgramUse(&g_program);

    // Vertices: position and texture coordinates as floats, colour as bytes.
    u32 attributes[2] = {GPU_ATTRIBFMT(0, 2, GPU_FLOAT) | GPU_ATTRIBFMT(1, 2, GPU_FLOAT) |
                             GPU_ATTRIBFMT(2, 4, GPU_UNSIGNED_BYTE),
                         ((0xfffu << 16) & ~(7u << 16)) | (2u << 28)};
    GPUCMD_AddIncrementalWrites(GPUREG_ATTRIBBUFFERS_FORMAT_LOW, attributes, 2);
    GPUCMD_AddMaskedWrite(GPUREG_VSH_INPUTBUFFER_CONFIG, 0xb, 0xa0000000 | 2);
    GPUCMD_AddWrite(GPUREG_VSH_NUM_ATTR, 2);
    u32 permutation[2] = {0x210, 0};
    GPUCMD_AddIncrementalWrites(GPUREG_VSH_ATTRIBUTES_PERMUTATION_LOW, permutation, 2);
    u32 buffers[36] = {};
    buffers[0] = physical(vertices) - BufferBase;
    buffers[1] = 0x210;
    buffers[2] = (u32(sizeof(ImDrawVert)) << 16) | (3u << 28);
    GPUCMD_AddWrite(GPUREG_ATTRIBBUFFERS_LOC, BufferBase >> 3);
    GPUCMD_AddIncrementalWrites(GPUREG_ATTRIBBUFFER0_OFFSET, buffers, 36);

    // No culling, depth or stencil test; "over" blending.
    GPUCMD_AddWrite(GPUREG_DEPTHMAP_ENABLE, 1);
    GPUCMD_AddWrite(GPUREG_FACECULLING_CONFIG, GPU_CULL_NONE);
    u32 depth[2] = {f32tof24(-1.f), f32tof24(0.f)};
    GPUCMD_AddIncrementalWrites(GPUREG_DEPTHMAP_SCALE, depth, 2);
    u32 tests[4] = {0, 0, 0, (GPU_ALWAYS << 4) | (GPU_WRITE_COLOR << 8)};
    GPUCMD_AddIncrementalWrites(GPUREG_FRAGOP_ALPHA_TEST, tests, 4);
    GPUCMD_AddWrite(GPUREG_BLEND_COLOR, 0);
    GPUCMD_AddWrite(GPUREG_BLEND_FUNC, GPU_BLEND_ADD | (GPU_BLEND_ADD << 8) | (GPU_SRC_ALPHA << 16) |
                                           (GPU_ONE_MINUS_SRC_ALPHA << 20) | (GPU_SRC_ALPHA << 24) |
                                           (u32(GPU_ONE_MINUS_SRC_ALPHA) << 28));
    GPUCMD_AddWrite(GPUREG_LOGIC_OP, GPU_LOGICOP_COPY);
    GPUCMD_AddMaskedWrite(GPUREG_COLOR_OPERATION, 7, 0xe40100);
    GPUCMD_AddMaskedWrite(GPUREG_EARLYDEPTH_TEST1, 1, 0);
    GPUCMD_AddWrite(GPUREG_EARLYDEPTH_TEST2, 0);

    // Texture unit 0 only: the font.
    if (g_font.pixels) {
        u32 texture[5] = {0, u32(g_font.width) << 16 | u32(g_font.height),
                          GPU_TEXTURE_MAG_FILTER(GPU_NEAREST) | GPU_TEXTURE_MIN_FILTER(GPU_NEAREST) |
                              GPU_TEXTURE_WRAP_S(GPU_CLAMP_TO_EDGE) | GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE),
                          0, physical(g_font.pixels) >> 3};
        GPUCMD_AddIncrementalWrites(GPUREG_TEXUNIT0_BORDER_COLOR, texture, 5);
        GPUCMD_AddWrite(GPUREG_TEXUNIT0_TYPE, GPU_A8);
    }
    GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 0xb, (g_font.pixels ? 1u : 0u) | (1u << 12));
    GPUCMD_AddMaskedWrite(GPUREG_TEXUNIT_CONFIG, 0x4, 1u << 16);
    GPUCMD_AddWrite(GPUREG_TEXUNIT0_SHADOW, 1);

    // Combiner 0: the vertex colour, its alpha times the font's; 1 to 5 pass it on.
    GPUCMD_AddMaskedWrite(GPUREG_TEXENV_UPDATE_BUFFER, 0x7, 0);
    GPUCMD_AddWrite(GPUREG_TEXENV_BUFFER_COLOR, 0xffffffff);
    GPUCMD_AddWrite(GPUREG_FOG_COLOR, 0);
    for (int stage = 0; stage < 6; ++stage) {
        u32 env[5];
        if (stage == 0) {
            const u32 alpha = g_font.pixels ? GPU_TEVSOURCES(GPU_TEXTURE0, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR)
                                            : GPU_TEVSOURCES(GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR);
            env[0] = GPU_TEVSOURCES(GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR) | alpha << 16;
            env[2] = GPU_REPLACE | ((g_font.pixels ? GPU_MODULATE : GPU_REPLACE) << 16);
        } else {
            env[0] = GPU_TEVSOURCES(GPU_PREVIOUS, 0, 0) | GPU_TEVSOURCES(GPU_PREVIOUS, 0, 0) << 16;
            env[2] = GPU_REPLACE | (GPU_REPLACE << 16);
        }
        env[1] = 0;
        env[3] = 0xffffffff;
        env[4] = 0;
        GPUCMD_AddIncrementalWrites(GPUREG_TEXENV0_SOURCE + (stage >= 4 ? stage + 2 : stage) * 8, env, 5);
    }
    GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE0, 0);
    GPUCMD_AddWrite(GPUREG_LIGHTING_ENABLE1, 1);

    // ImGui's landscape screen onto the portrait colour buffer (citro3d's
    // Mtx_OrthoTilt), each row stored w, z, y, x.
    const float left = 0, right = Width, top = 0, bottom = Height, near = -1, far = 1;
    float rows[4][4] = {};
    rows[0][1] = 2.f / (top - bottom);
    rows[0][3] = (bottom + top) / (bottom - top);
    rows[1][0] = 2.f / (left - right);
    rows[1][3] = (left + right) / (right - left);
    rows[2][2] = 1.f / (near - far);
    rows[2][3] = 0.5f * (near + far) / (near - far) - 0.5f;
    rows[3][3] = 1.f;
    u32 uniform[16];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) memcpy(&uniform[r * 4 + 3 - c], &rows[r][c], 4);
    GPUCMD_AddWrite(GPUREG_VSH_FLOATUNIFORM_CONFIG, 0x80000000u | u32(g_projection));
    GPUCMD_AddWrites(GPUREG_VSH_FLOATUNIFORM_DATA, uniform, 16);
}

void draw_elements(const void* indices, int count) {
    GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 2, GPU_GEOMETRY_PRIM);
    GPUCMD_AddWrite(GPUREG_RESTART_PRIMITIVE, 1);
    GPUCMD_AddWrite(GPUREG_INDEXBUFFER_CONFIG, (physical(indices) - BufferBase) | (1u << 31));
    GPUCMD_AddWrite(GPUREG_NUMVERTICES, count);
    GPUCMD_AddWrite(GPUREG_VERTEX_OFFSET, 0);
    GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG, 2, 0x100);
    GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG2, 2, 0x100);
    GPUCMD_AddMaskedWrite(GPUREG_START_DRAW_FUNC0, 1, 0);
    GPUCMD_AddWrite(GPUREG_DRAWELEMENTS, 1);
    GPUCMD_AddMaskedWrite(GPUREG_START_DRAW_FUNC0, 1, 1);
    GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG, 2, 0);
    GPUCMD_AddMaskedWrite(GPUREG_GEOSTAGE_CONFIG2, 2, 0);
    GPUCMD_AddWrite(GPUREG_VTX_FUNC, 1);
    GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
    GPUCMD_AddMaskedWrite(GPUREG_PRIMITIVE_CONFIG, 0x8, 0);
}

// ImGui's draw lists as GPU commands; false when nothing fits or shows.
bool record(ImDrawData* draw, uint32_t colour, uint32_t targetStride) {
    uint8_t* frame = g_gpu + g_fontBytes + (g_frame & 1) * FrameBytes;
    uint8_t* vertices = frame;
    uint8_t* indices = frame + VertexBytes;
    const size_t vertexBytes = size_t(draw->TotalVtxCount) * sizeof(ImDrawVert);
    const size_t indexBytes = size_t(draw->TotalIdxCount) * sizeof(ImDrawIdx);
    if (!draw->CmdListsCount || vertexBytes > VertexBytes || indexBytes > IndexBytes) return false;

    GPUCMD_SetBuffer(g_commands, CommandWords, 0);
    bind_state(colour, vertices, targetStride);
    size_t vertexOffset = 0, indexOffset = 0;
    u32 scissor[3] = {GPU_SCISSOR_DISABLE, 0, 0};
    for (const ImDrawList* list : draw->CmdLists) {
        memcpy(vertices + vertexOffset, list->VtxBuffer.Data, size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert));
        memcpy(indices + indexOffset, list->IdxBuffer.Data, size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
        for (const ImDrawCmd& command : list->CmdBuffer) {
            if (command.UserCallback) continue;
            const int x0 = int(fmaxf(command.ClipRect.x, 0.f)), y0 = int(fmaxf(command.ClipRect.y, 0.f));
            const int x1 = int(fminf(command.ClipRect.z, float(Width)));
            const int y1 = int(fminf(command.ClipRect.w, float(Height)));
            if (x1 <= x0 || y1 <= y0) continue;
            // The clip rectangle turned like the screen: buffer x runs up the
            // screen, buffer y from the screen's right.
            scissor[0] = GPU_SCISSOR_NORMAL;
            scissor[1] = u32(Width - x1) << 16 | u32(Height - y1);
            scissor[2] = u32(Width - x0 - 1) << 16 | u32(Height - y0 - 1);
            GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, scissor, 3);
            GPUCMD_AddWrite(GPUREG_ATTRIBBUFFER0_OFFSET,
                            physical(vertices + vertexOffset + command.VtxOffset * sizeof(ImDrawVert)) - BufferBase);
            draw_elements(indices + indexOffset + command.IdxOffset * sizeof(ImDrawIdx), int(command.ElemCount));
        }
        vertexOffset += size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert);
        indexOffset += size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
    }
    scissor[0] = GPU_SCISSOR_DISABLE;
    GPUCMD_AddIncrementalWrites(GPUREG_SCISSORTEST_MODE, scissor, 3);
    // ImGui's pixels reach the colour buffer before it is copied.
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_FLUSH, 1);
    GPUCMD_AddWrite(GPUREG_FRAMEBUFFER_INVALIDATE, 1);
    flush(frame, FrameBytes);
    ++g_frame;
    return true;
}

// The 3DS look: no anti-aliasing (which the GPU would only blur at this size)
// and square corners.
void adjust_style(ImGuiStyle& style) {
    style.AntiAliasedLines = style.AntiAliasedLinesUseTex = style.AntiAliasedFill = false;
    style.WindowRounding = style.ChildRounding = style.FrameRounding = style.PopupRounding = 0.f;
    style.ScrollbarRounding = style.GrabRounding = style.TabRounding = 0.f;
}

bool start() {
    if (!g_setup.gx_state || !g_setup.add_command || !g_setup.split_command_list || !imgui::memory::acquire())
        return false;
    g_commands = static_cast<uint32_t*>(imgui::memory::allocate(CommandWords * 4, 16));
    // The font gets what the two frames leave.
    if (!g_commands || g_setup.gpu_memory <= 2 * FrameBytes) return false;
    u32 linear = 0;
    Result rc = svcControlMemory(&linear, 0, 0, g_setup.gpu_memory, MEMOP_ALLOC_LINEAR,
                                  MemPerm(MEMPERM_READ | MEMPERM_WRITE));
    if (R_FAILED(rc) && g_setup.gpu_reservation) {
        // Merely excluding pages from a game's allocator does not release
        // their physical backing or the process's memory quota. Reassign only
        // the mod's explicit reserve; keyboard and socket pages stay mapped.
        const uintptr_t address = uintptr_t(g_setup.gpu_reservation(g_setup.gpu_memory));
        const size_t bytes = g_setup.gpu_memory;
        MemInfo info;
        PageInfo page;
        if (!address || (address & 0xfff) || !bytes || (bytes & 0xfff) ||
            address < 0x08000000 || address >= 0x10000000 || bytes > 0x10000000 - address ||
            R_FAILED(svcQueryMemory(&info, &page, address)) ||
            info.state != MEMSTATE_PRIVATE || address < info.base_addr ||
            address - info.base_addr > info.size || bytes > info.size - (address - info.base_addr))
            return false;
        u32 unused = 0;
        if (R_FAILED(svcControlMemory(&unused, address, 0, bytes, MEMOP_FREE, MemPerm(0))))
            return false;
        rc = svcControlMemory(&linear, 0, 0, bytes, MEMOP_ALLOC_LINEAR,
                              MemPerm(MEMPERM_READ | MEMPERM_WRITE));
    }
    if (R_FAILED(rc)) return false;
    g_gpu = reinterpret_cast<uint8_t*>(linear);
    g_fontBytes = g_setup.gpu_memory - 2 * FrameBytes;
    g_dvlb = DVLB_ParseFile(const_cast<u32*>(reinterpret_cast<const u32*>(kImguiShader)), sizeof(kImguiShader));
    if (!g_dvlb) return false;
    shaderProgramInit(&g_program);
    shaderProgramSetVsh(&g_program, &g_dvlb->DVLE[0]);
    g_projection = shaderInstanceGetUniformLocation(g_program.vertexShader, "projection");
    if (g_projection < 0) return false;
    imgui::context::create();
    imgui::context::adjust_style(adjust_style);
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "modrelay_3ds";
    io.BackendRendererName = "modrelay_pica";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    // The GPU's copies are in linear memory: ImGui's pixels alone in its own.
    imgui::context::limit_atlas(1);
    g_extraPad = mr_3ds_extra_pad();
    g_lastTick = svcGetSystemTick();
    return true;
}

}

// The C++ runtime the Hub's classes need without the standard library: their
// deleting destructors name operator delete, though nothing is ever deleted
// (the Hub's objects are static).
void operator delete(void* pointer) noexcept { imgui::memory::release(pointer); }
void operator delete(void* pointer, size_t) noexcept { imgui::memory::release(pointer); }
extern "C" void __cxa_pure_virtual() {
    for (;;) __asm__ volatile("bkpt #0");
}

extern "C" {

// newlib's formatting (ImGui's numbers and labels) keeps its state per thread
// through __getreent; ImGui only runs on the game's render thread.
struct _reent* __getreent(void) {
    static struct _reent reent;
    static bool ready;
    if (!ready) {
        _REENT_INIT_PTR(&reent);
        ready = true;
    }
    return &reent;
}

void mr_imgui_3ds_install(const mr_imgui_3ds_setup* setup) {
    g_setup = *setup;
    imgui::set_zone(zone);
    // The 3DS has no stick clicks.
    imgui::set_toggle_buttons(imgui::ButtonL | imgui::ButtonR | imgui::ButtonMinus);
}

bool mr_imgui_3ds_add_draw(void (*callback)(void)) { return imgui::add_draw(callback); }

void mr_imgui_3ds_test_window(void) { imgui::show_test_window(); }

bool mr_imgui_3ds_pad_captured(void) { return imgui::pad_captured(); }

void mr_imgui_3ds_set_touch_blocking(bool blocking) { imgui::set_pointer_blocking(blocking); }

bool mr_imgui_3ds_block_touch(bool touching, uint16_t x, uint16_t y) {
    return imgui::pointer_blocked(touching, x, y);
}

static void present(bool beforeTransfer) {
    if (g_failed || !imgui::context::has_callbacks()) return;
    if (!ImGui::GetCurrentContext() && !start()) {
        g_failed = true;
        return;
    }
    auto* list = *reinterpret_cast<CommandList* const*>(g_setup.gx_state + 0x9c);
    const Request* transfer = list ? bottom_transfer(list) : nullptr;
    if (!transfer || list->requestCount + 2 > list->requestCapacity) return;
    const uint32_t transferIndex = uint32_t((reinterpret_cast<const uint8_t*>(transfer) - list->requests) /
                                            sizeof(Request));
    // The inline API must run at transfer production, never after the CPU
    // has recorded subsequent passes which would need their state restored.
    if (beforeTransfer && transferIndex + 1 != list->requestCount) return;

    const imgui::input::Sample sample = read_input();
    const Request copy = *transfer;
    const uint32_t colour = physical(reinterpret_cast<const void*>(uintptr_t(copy.source)));
    const uint32_t stride = copy.inputSize & 0xffff;
    if (!colour) return;
    // Building ImGui's frame takes the console several milliseconds. Every
    // other frame without new buttons or touch, the last drawing is sent
    // again: its vertices stay in place until the next frame after it.
    Recorded& recorded = g_recorded;
    const bool reuse = recorded.valid && !recorded.reused && recorded.colour == colour &&
        recorded.stride == stride && recorded.buttons == sample.buttons &&
        recorded.touching == sample.touching && recorded.touch[0] == sample.touch[0] &&
        recorded.touch[1] == sample.touch[1];
    if (reuse) {
        recorded.reused = true;
    } else {
        // ImGui measures the game's frames: a reused one counts as its own.
        const uint64_t now = svcGetSystemTick();
        const float delta = float(now - g_lastTick) / TicksPerSecond / (recorded.reused ? 2.f : 1.f);
        g_lastTick = now;
        ImDrawData* draw = imgui::context::frame(Width, Height, 1.f, delta, sample);
        update_textures(draw);
        recorded.valid = record(draw, colour, stride);
        if (!recorded.valid) return;
        u32* buffer;
        u32 capacity;
        GPUCMD_GetBuffer(&buffer, &capacity, &recorded.used);
        recorded.reused = false;
        recorded.colour = colour;
        recorded.stride = stride;
        recorded.buttons = sample.buttons;
        recorded.touching = sample.touching;
        recorded.touch[0] = sample.touch[0];
        recorded.touch[1] = sample.touch[1];
    }
    u32* commands = g_commands;
    const u32 used = recorded.used;
    if (beforeTransfer)
        reinterpret_cast<void (*)()>(g_setup.split_command_list)();
    using AddCommand = void (*)(const void* buffer, int size, int copy);
    reinterpret_cast<AddCommand>(g_setup.add_command)(commands, int(used * 4), 1);
    const uint32_t before = list->requestCount;
    reinterpret_cast<void (*)()>(g_setup.split_command_list)();
    if (list->requestCount != before + 1 || list->requestCount >= list->requestCapacity) return;
    if (beforeTransfer) {
        // Keep the native copy exactly once. Its source may be reused by the
        // very next pass, so ImGui must execute before the original copy.
        Request overlay;
        memcpy(&overlay, list->requests + before * sizeof(Request), sizeof(Request));
        memmove(list->requests + (transferIndex + 1) * sizeof(Request),
                list->requests + transferIndex * sizeof(Request),
                (before - transferIndex) * sizeof(Request));
        memcpy(list->requests + transferIndex * sizeof(Request), &overlay, sizeof(Request));
    } else {
        // Frame-end mode is for games whose bottom render target remains
        // available: append its copy after drawing the overlay.
        memcpy(list->requests + list->requestCount * sizeof(Request), &copy, sizeof(Request));
        ++list->requestCount;
    }
    if (g_setup.invalidate_state) g_setup.invalidate_state();
}

void mr_imgui_3ds_present(void) { present(false); }
void mr_imgui_3ds_present_before_transfer(void) { present(true); }

}
