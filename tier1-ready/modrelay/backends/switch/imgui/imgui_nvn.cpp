// Dear ImGui renderer for NVN, the Switch graphics API.
//
// The game's NVN entry points come from nvnBootstrapLoader and
// nvnDeviceGetProcAddress; hooking the loader lets the backend hand the game
// wrappers for the few functions it needs to watch: device creation and its
// window origin, window textures, the bound texture and sampler pools, and the
// present. On each present it records its own command buffer, which draws the
// ImGui frame into the window texture about to be shown, and submits it on the
// presenting queue just before the game's present.
//
// Hooking approach after the imgui-xeno project (GPL-2.0),
// whose precompiled shaders this backend uses (imgui_shader.inc). Unlike it,
// the backend owns its command buffer and memory and binds the window texture
// itself, so it needs nothing game-specific. In a recompiled game, the hook
// is on main's import of the loader (backends/switch/recomp/hooks.hpp).
#include <modrelay/imgui.hpp>
#include <modrelay/switch.hpp>
#include <imgui/context.hpp>
#include <imgui/memory.hpp>
#include "imgui_input.hpp"
#include "symbols.hpp"
#include <nvn/nvn.h>
#include <algorithm>
#include <cstring>

#include "imgui_shader.inc"

namespace {

#define MODRELAY_NVN_PROCS(X)                                                   \
    X(DeviceGetInteger, DEVICEGETINTEGER)                                       \
    X(DeviceGetTextureHandle, DEVICEGETTEXTUREHANDLE)                           \
\
    X(QueueSubmitCommands, QUEUESUBMITCOMMANDS)                                 \
    X(QueueFenceSync, QUEUEFENCESYNC)                                           \
    X(SyncInitialize, SYNCINITIALIZE)                                           \
    X(SyncWait, SYNCWAIT)                                                       \
    X(MemoryPoolBuilderSetDefaults, MEMORYPOOLBUILDERSETDEFAULTS)               \
    X(MemoryPoolBuilderSetDevice, MEMORYPOOLBUILDERSETDEVICE)                   \
    X(MemoryPoolBuilderSetFlags, MEMORYPOOLBUILDERSETFLAGS)                     \
    X(MemoryPoolBuilderSetStorage, MEMORYPOOLBUILDERSETSTORAGE)                 \
    X(MemoryPoolInitialize, MEMORYPOOLINITIALIZE)                               \
    X(MemoryPoolFinalize, MEMORYPOOLFINALIZE)                                   \
    X(MemoryPoolGetBufferAddress, MEMORYPOOLGETBUFFERADDRESS)                   \
    X(CommandBufferInitialize, COMMANDBUFFERINITIALIZE)                         \
    X(CommandBufferAddCommandMemory, COMMANDBUFFERADDCOMMANDMEMORY)             \
    X(CommandBufferAddControlMemory, COMMANDBUFFERADDCONTROLMEMORY)             \
    X(CommandBufferBeginRecording, COMMANDBUFFERBEGINRECORDING)                 \
    X(CommandBufferEndRecording, COMMANDBUFFERENDRECORDING)                     \
    X(CommandBufferSetRenderTargets, COMMANDBUFFERSETRENDERTARGETS)             \
    X(CommandBufferSetViewport, COMMANDBUFFERSETVIEWPORT)                       \
    X(CommandBufferSetScissor, COMMANDBUFFERSETSCISSOR)                         \
    X(CommandBufferBindProgram, COMMANDBUFFERBINDPROGRAM)                       \
    X(CommandBufferBindUniformBuffer, COMMANDBUFFERBINDUNIFORMBUFFER)           \
    X(CommandBufferBindVertexBuffer, COMMANDBUFFERBINDVERTEXBUFFER)             \
    X(CommandBufferBindVertexAttribState, COMMANDBUFFERBINDVERTEXATTRIBSTATE)   \
    X(CommandBufferBindVertexStreamState, COMMANDBUFFERBINDVERTEXSTREAMSTATE)   \
    X(CommandBufferBindBlendState, COMMANDBUFFERBINDBLENDSTATE)                 \
    X(CommandBufferBindColorState, COMMANDBUFFERBINDCOLORSTATE)                 \
    X(CommandBufferBindChannelMaskState, COMMANDBUFFERBINDCHANNELMASKSTATE)     \
    X(CommandBufferBindPolygonState, COMMANDBUFFERBINDPOLYGONSTATE)             \
    X(CommandBufferBindDepthStencilState, COMMANDBUFFERBINDDEPTHSTENCILSTATE)   \
    X(CommandBufferBindMultisampleState, COMMANDBUFFERBINDMULTISAMPLESTATE)     \
    X(CommandBufferSetTexturePool, COMMANDBUFFERSETTEXTUREPOOL)                 \
    X(CommandBufferSetSamplerPool, COMMANDBUFFERSETSAMPLERPOOL)                 \
    X(CommandBufferBindTexture, COMMANDBUFFERBINDTEXTURE)                       \
    X(CommandBufferDrawElementsBaseVertex, COMMANDBUFFERDRAWELEMENTSBASEVERTEX) \
    X(ProgramInitialize, PROGRAMINITIALIZE)                                     \
    X(ProgramSetShaders, PROGRAMSETSHADERS)                                     \
    X(TextureBuilderSetDefaults, TEXTUREBUILDERSETDEFAULTS)                     \
    X(TextureBuilderSetDevice, TEXTUREBUILDERSETDEVICE)                         \
    X(TextureBuilderSetTarget, TEXTUREBUILDERSETTARGET)                         \
    X(TextureBuilderSetFormat, TEXTUREBUILDERSETFORMAT)                             X(TextureBuilderSetSwizzle, TEXTUREBUILDERSETSWIZZLE)                       \
    X(TextureBuilderSetSize2D, TEXTUREBUILDERSETSIZE2D)                         \
    X(TextureBuilderSetStorage, TEXTUREBUILDERSETSTORAGE)                       \
    X(TextureBuilderGetStorageSize, TEXTUREBUILDERGETSTORAGESIZE)               \
    X(TextureInitialize, TEXTUREINITIALIZE)                                     \
    X(TextureFinalize, TEXTUREFINALIZE)                                         \
    X(TextureWriteTexels, TEXTUREWRITETEXELS)                                   \
    X(TextureFlushTexels, TEXTUREFLUSHTEXELS)                                   \
    X(TextureGetWidth, TEXTUREGETWIDTH)                                         \
    X(TextureGetHeight, TEXTUREGETHEIGHT)                                       \
    X(SamplerBuilderSetDefaults, SAMPLERBUILDERSETDEFAULTS)                     \
    X(SamplerBuilderSetDevice, SAMPLERBUILDERSETDEVICE)                         \
    X(SamplerBuilderSetMinMagFilter, SAMPLERBUILDERSETMINMAGFILTER)             \
    X(SamplerBuilderSetWrapMode, SAMPLERBUILDERSETWRAPMODE)                     \
    X(SamplerInitialize, SAMPLERINITIALIZE)                                     \
    X(TexturePoolInitialize, TEXTUREPOOLINITIALIZE)                             \
    X(TexturePoolRegisterTexture, TEXTUREPOOLREGISTERTEXTURE)                   \
    X(SamplerPoolInitialize, SAMPLERPOOLINITIALIZE)                             \
    X(SamplerPoolRegisterSampler, SAMPLERPOOLREGISTERSAMPLER)                   \
    X(BlendStateSetDefaults, BLENDSTATESETDEFAULTS)                             \
    X(BlendStateSetBlendFunc, BLENDSTATESETBLENDFUNC)                           \
    X(BlendStateSetBlendEquation, BLENDSTATESETBLENDEQUATION)                   \
    X(ColorStateSetDefaults, COLORSTATESETDEFAULTS)                             \
    X(ColorStateSetBlendEnable, COLORSTATESETBLENDENABLE)                       \
    X(ChannelMaskStateSetDefaults, CHANNELMASKSTATESETDEFAULTS)                 \
    X(PolygonStateSetDefaults, POLYGONSTATESETDEFAULTS)                         \
    X(PolygonStateSetCullFace, POLYGONSTATESETCULLFACE)                         \
    X(PolygonStateSetPolygonMode, POLYGONSTATESETPOLYGONMODE)                   \
    X(DepthStencilStateSetDefaults, DEPTHSTENCILSTATESETDEFAULTS)               \
    X(MultisampleStateSetDefaults, MULTISAMPLESTATESETDEFAULTS)                 \
    X(VertexAttribStateSetDefaults, VERTEXATTRIBSTATESETDEFAULTS)               \
    X(VertexAttribStateSetFormat, VERTEXATTRIBSTATESETFORMAT)                   \
    X(VertexStreamStateSetDefaults, VERTEXSTREAMSTATESETDEFAULTS)               \
    X(VertexStreamStateSetStride, VERTEXSTREAMSTATESETSTRIDE)                   \
    X(WindowGetCrop, WINDOWGETCROP)

#define MODRELAY_NVN_DECLARE(name, upper) PFNNVN##upper##PROC name;
struct Procs { MODRELAY_NVN_PROCS(MODRELAY_NVN_DECLARE) };
#undef MODRELAY_NVN_DECLARE

constexpr int MaxWindows = 4;
constexpr int MaxWindowTextures = 4;
constexpr int MaxTextures = 8;
constexpr int FrameCount = 2;
constexpr size_t CommandSize = 0x10000;
constexpr size_t ControlSize = 0x2000;
constexpr size_t UniformSize = 0x100;
// The first vertex and index room of the frames, taken while the memory is
// still in one piece (a menu with many rows needs ~16k vertices); a draw that
// needs more grows them.
constexpr size_t VertexSize = 0x60000;
constexpr size_t IndexSize = 0x30000;
constexpr size_t GrowStep = 0x10000;
// Nanoseconds the render thread waits for a frame's previous use to finish.
constexpr uint64_t FrameWait = 50'000'000;

constexpr size_t align_up(size_t value, size_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

// Memory pools take whole pages.
constexpr size_t frame_size(size_t vertices, size_t indices) {
    return align_up(CommandSize + UniformSize + vertices + indices, 0x1000);
}

struct Window {
    const NVNwindow* window;
    int count;
    NVNtexture* textures[MaxWindowTextures];
};

struct Texture {
    bool used;
    NVNmemoryPool pool;
    void* memory;
    NVNtexture texture;
};

struct Frame {
    bool pending;
    NVNsync sync;
    NVNmemoryPool pool;
    uint8_t* memory;
    void* control;
};

struct State {
    // Originals of the wrapped entry points.
    PFNNVNDEVICEGETPROCADDRESSPROC getProc;
    PFNNVNDEVICEINITIALIZEPROC deviceInitialize;
    PFNNVNDEVICESETWINDOWORIGINMODEPROC setWindowOriginMode;
    PFNNVNWINDOWBUILDERSETTEXTURESPROC windowBuilderSetTextures;
    PFNNVNWINDOWINITIALIZEPROC windowInitialize;
    PFNNVNCOMMANDBUFFERSETTEXTUREPOOLPROC setTexturePool;
    PFNNVNCOMMANDBUFFERSETSAMPLERPOOLPROC setSamplerPool;
    PFNNVNQUEUEPRESENTTEXTUREPROC presentTexture;

    NVNdevice* device;
    // The device's window origin, as the game set it (NVN starts at lower
    // left). Watched rather than read: a recompiled game's NVN may set it
    // without answering nvnDeviceGetWindowOriginMode.
    NVNwindowOriginMode originMode = NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT;
    Procs nvn;
    // The pools the game bound last: the ImGui commands replace them, so the
    // command buffer binds them again when it ends.
    const NVNtexturePool* gameTexturePool;
    const NVNsamplerPool* gameSamplerPool;

    // Textures given to the last window builder, then each window's.
    const NVNwindowBuilder* builder;
    int builderCount;
    NVNtexture* builderTextures[MaxWindowTextures];
    Window windows[MaxWindows];

    bool failed;
    uint64_t lastTick;
    unsigned frame;
    int textureBase;
    int samplerId;
    NVNcommandBuffer commands;
    NVNprogram program;
    NVNmemoryPool shaderPool;
    NVNmemoryPool descriptorPool;
    NVNtexturePool texturePool;
    NVNsamplerPool samplerPool;
    NVNsampler sampler;
    NVNvertexAttribState attributes[3];
    NVNvertexStreamState stream;
    Texture textures[MaxTextures];
    Frame frames[FrameCount];
    // Bytes for vertices and indices after each frame's commands and uniforms.
    size_t vertices, indices;
};

State g{};

namespace imgui_memory = modrelay::imgui::memory;

void* allocate_pages(size_t size) {
    void* memory = imgui_memory::allocate(size, 0x1000);
    if (memory) std::memset(memory, 0, size);
    return memory;
}

bool create_pool(NVNmemoryPool* pool, void* memory, size_t size, int flags) {
    NVNmemoryPoolBuilder builder;
    g.nvn.MemoryPoolBuilderSetDefaults(&builder);
    g.nvn.MemoryPoolBuilderSetDevice(&builder, g.device);
    g.nvn.MemoryPoolBuilderSetFlags(&builder, flags);
    g.nvn.MemoryPoolBuilderSetStorage(&builder, memory, size);
    return g.nvn.MemoryPoolInitialize(pool, &builder);
}

constexpr int SharedFlags = NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED | NVN_MEMORY_POOL_FLAGS_GPU_CACHED;

bool load_procs() {
    bool complete = true;
#define MODRELAY_NVN_LOAD(name, upper)                                                           \
    g.nvn.name = reinterpret_cast<PFNNVN##upper##PROC>(g.getProc(g.device, "nvn" #name)); \
    complete = complete && g.nvn.name;
    MODRELAY_NVN_PROCS(MODRELAY_NVN_LOAD)
#undef MODRELAY_NVN_LOAD
    return complete;
}

bool create_shaders() {
    // The GPU reads past a shader's end: the console's driver wants a padding
    // after the code (emulators do not check).
    int padding = 0;
    g.nvn.DeviceGetInteger(g.device, NVN_DEVICE_INFO_SHADER_CODE_MEMORY_POOL_PADDING_SIZE, &padding);
    const size_t size = align_up(sizeof(kImguiShader) + size_t(padding > 0 ? padding : 0x400), 0x1000);
    void* code = allocate_pages(size);
    if (!code) return false;
    std::memcpy(code, kImguiShader, sizeof(kImguiShader));
    if (!create_pool(&g.shaderPool, code, size, SharedFlags | NVN_MEMORY_POOL_FLAGS_SHADER_CODE))
        return false;
    uint32_t offsets[4];
    std::memcpy(offsets, kImguiShader, sizeof(offsets));
    const NVNbufferAddress address = g.nvn.MemoryPoolGetBufferAddress(&g.shaderPool);
    const NVNshaderData shaders[2] = {
        {address + offsets[3], kImguiShader + offsets[1]},
        {address + offsets[2], kImguiShader + offsets[0]},
    };
    return g.nvn.ProgramInitialize(&g.program, g.device) &&
           g.nvn.ProgramSetShaders(&g.program, 2, shaders);
}

bool create_pools() {
    int textureSize = 0, samplerSize = 0, reservedTextures = 0, reservedSamplers = 0;
    g.nvn.DeviceGetInteger(g.device, NVN_DEVICE_INFO_TEXTURE_DESCRIPTOR_SIZE, &textureSize);
    g.nvn.DeviceGetInteger(g.device, NVN_DEVICE_INFO_SAMPLER_DESCRIPTOR_SIZE, &samplerSize);
    g.nvn.DeviceGetInteger(g.device, NVN_DEVICE_INFO_RESERVED_TEXTURE_DESCRIPTORS, &reservedTextures);
    g.nvn.DeviceGetInteger(g.device, NVN_DEVICE_INFO_RESERVED_SAMPLER_DESCRIPTORS, &reservedSamplers);
    const int textureCount = reservedTextures + MaxTextures;
    const int samplerCount = reservedSamplers + 1;
    const size_t samplerBytes = align_up(size_t(samplerSize) * samplerCount, 0x100);
    const size_t size = align_up(samplerBytes + size_t(textureSize) * textureCount, 0x1000);
    void* memory = allocate_pages(size);
    if (!memory || !create_pool(&g.descriptorPool, memory, size, SharedFlags)) return false;
    if (!g.nvn.SamplerPoolInitialize(&g.samplerPool, &g.descriptorPool, 0, samplerCount) ||
        !g.nvn.TexturePoolInitialize(&g.texturePool, &g.descriptorPool, samplerBytes, textureCount))
        return false;
    g.textureBase = reservedTextures;
    g.samplerId = reservedSamplers;

    NVNsamplerBuilder builder;
    g.nvn.SamplerBuilderSetDefaults(&builder);
    g.nvn.SamplerBuilderSetDevice(&builder, g.device);
    g.nvn.SamplerBuilderSetMinMagFilter(&builder, NVN_MIN_FILTER_LINEAR, NVN_MAG_FILTER_LINEAR);
    g.nvn.SamplerBuilderSetWrapMode(&builder, NVN_WRAP_MODE_CLAMP_TO_EDGE,
                                    NVN_WRAP_MODE_CLAMP_TO_EDGE, NVN_WRAP_MODE_CLAMP_TO_EDGE);
    if (!g.nvn.SamplerInitialize(&g.sampler, &builder)) return false;
    g.nvn.SamplerPoolRegisterSampler(&g.samplerPool, g.samplerId, &g.sampler);
    return true;
}

void release_frame(Frame& frame) {
    if (!frame.memory) return;
    g.nvn.MemoryPoolFinalize(&frame.pool);
    imgui_memory::release(frame.memory);
    frame.memory = nullptr;
}

// Every frame's memory, one after the other: released together, they merge
// back into one block to grow from.
bool allocate_frames(size_t vertices, size_t indices) {
    const size_t size = frame_size(vertices, indices);
    int made = 0;
    for (; made < FrameCount; ++made) {
        Frame& frame = g.frames[made];
        frame.memory = static_cast<uint8_t*>(allocate_pages(size));
        if (!frame.memory) break;
        if (!create_pool(&frame.pool, frame.memory, size, SharedFlags)) {
            imgui_memory::release(frame.memory);
            frame.memory = nullptr;
            break;
        }
    }
    if (made == FrameCount) {
        g.vertices = vertices;
        g.indices = indices;
        return true;
    }
    while (made-- > 0) release_frame(g.frames[made]);
    return false;
}

bool create_frames() {
    if (!g.nvn.CommandBufferInitialize(&g.commands, g.device) || !allocate_frames(VertexSize, IndexSize))
        return false;
    for (Frame& frame : g.frames) {
        frame.control = imgui_memory::allocate(ControlSize, 0x100);
        if (!frame.control || !g.nvn.SyncInitialize(&frame.sync, g.device)) return false;
    }
    g.nvn.VertexAttribStateSetDefaults(&g.attributes[0]);
    g.nvn.VertexAttribStateSetFormat(&g.attributes[0], NVN_FORMAT_RG32F, offsetof(ImDrawVert, pos));
    g.nvn.VertexAttribStateSetDefaults(&g.attributes[1]);
    g.nvn.VertexAttribStateSetFormat(&g.attributes[1], NVN_FORMAT_RG32F, offsetof(ImDrawVert, uv));
    g.nvn.VertexAttribStateSetDefaults(&g.attributes[2]);
    g.nvn.VertexAttribStateSetFormat(&g.attributes[2], NVN_FORMAT_RGBA8, offsetof(ImDrawVert, col));
    g.nvn.VertexStreamStateSetDefaults(&g.stream);
    g.nvn.VertexStreamStateSetStride(&g.stream, sizeof(ImDrawVert));
    return true;
}

bool initialize() {
    if (!load_procs() || !create_shaders() || !create_pools() || !create_frames()) return false;
    modrelay::imgui::context::create();
    ImGuiIO& io = ImGui::GetIO();
    io.BackendPlatformName = "modrelay_switch";
    io.BackendRendererName = "modrelay_nvn";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    // A quarter of RGBA32's memory, which the module's heap is short of.
    io.Fonts->TexDesiredFormat = ImTextureFormat_Alpha8;
    // Each texture: ImGui's pixels and the GPU's copy, both in ImGui's memory.
    modrelay::imgui::context::limit_atlas(2);
    g.lastTick = modrelay::platform::ticks();
    return true;
}

Texture* texture_slot(ImTextureData* data) {
    const ImTextureID id = data->GetTexID();
    for (int i = 0; i < MaxTextures; ++i)
        if (g.textures[i].used &&
            id == g.nvn.DeviceGetTextureHandle(g.device, g.textureBase + i, g.samplerId))
            return &g.textures[i];
    return nullptr;
}

// Every texture write waits for the frames in flight, which may still sample it.
void wait_frames() {
    for (Frame& frame : g.frames)
        if (frame.pending) {
            g.nvn.SyncWait(&frame.sync, FrameWait);
            frame.pending = false;
        }
}

void destroy_texture(ImTextureData* data) {
    if (Texture* texture = texture_slot(data)) {
        wait_frames();
        g.nvn.TextureFinalize(&texture->texture);
        g.nvn.MemoryPoolFinalize(&texture->pool);
        imgui_memory::release(texture->memory);
        *texture = {};
    }
    data->SetTexID(ImTextureID_Invalid);
    data->SetStatus(ImTextureStatus_Destroyed);
}

void write_texture(Texture* texture, ImTextureData* data) {
    const NVNcopyRegion region{0, 0, 0, data->Width, data->Height, 1};
    g.nvn.TextureWriteTexels(&texture->texture, nullptr, &region, data->GetPixels());
    g.nvn.TextureFlushTexels(&texture->texture, nullptr, &region);
    data->SetStatus(ImTextureStatus_OK);
}

void create_texture(ImTextureData* data) {
    int index = 0;
    while (index < MaxTextures && g.textures[index].used) ++index;
    const bool alpha = data->Format == ImTextureFormat_Alpha8;
    if (index == MaxTextures || (!alpha && data->Format != ImTextureFormat_RGBA32)) return;
    Texture& texture = g.textures[index];
    NVNtextureBuilder builder;
    g.nvn.TextureBuilderSetDefaults(&builder);
    g.nvn.TextureBuilderSetDevice(&builder, g.device);
    g.nvn.TextureBuilderSetTarget(&builder, NVN_TEXTURE_TARGET_2D);
    if (alpha) {
        // The font atlas: one byte a texel, read as white with that alpha.
        g.nvn.TextureBuilderSetFormat(&builder, NVN_FORMAT_R8);
        g.nvn.TextureBuilderSetSwizzle(&builder, NVN_TEXTURE_SWIZZLE_ONE, NVN_TEXTURE_SWIZZLE_ONE,
                                       NVN_TEXTURE_SWIZZLE_ONE, NVN_TEXTURE_SWIZZLE_R);
    } else {
        g.nvn.TextureBuilderSetFormat(&builder, NVN_FORMAT_RGBA8);
    }
    g.nvn.TextureBuilderSetSize2D(&builder, data->Width, data->Height);
    const size_t size = align_up(g.nvn.TextureBuilderGetStorageSize(&builder), 0x1000);
    texture.memory = allocate_pages(size);
    if (!texture.memory) return;
    if (!create_pool(&texture.pool, texture.memory, size, SharedFlags)) {
        imgui_memory::release(texture.memory);
        texture.memory = nullptr;
        return;
    }
    g.nvn.TextureBuilderSetStorage(&builder, &texture.pool, 0);
    if (!g.nvn.TextureInitialize(&texture.texture, &builder)) {
        g.nvn.MemoryPoolFinalize(&texture.pool);
        imgui_memory::release(texture.memory);
        texture.memory = nullptr;
        return;
    }
    texture.used = true;
    g.nvn.TexturePoolRegisterTexture(&g.texturePool, g.textureBase + index, &texture.texture, nullptr);
    data->SetTexID(g.nvn.DeviceGetTextureHandle(g.device, g.textureBase + index, g.samplerId));
    write_texture(&texture, data);
}

void update_textures(ImDrawData* draw) {
    if (!draw->Textures) return;
    for (ImTextureData* data : *draw->Textures) {
        if (data->Status == ImTextureStatus_WantCreate) {
            create_texture(data);
        } else if (data->Status == ImTextureStatus_WantUpdates) {
            if (Texture* texture = texture_slot(data)) {
                wait_frames();
                write_texture(texture, data);
            }
        } else if (data->Status == ImTextureStatus_WantDestroy && data->UnusedFrames > 0) {
            destroy_texture(data);
        }
    }
}

void bind_states() {
    NVNblendState blend;
    g.nvn.BlendStateSetDefaults(&blend);
    g.nvn.BlendStateSetBlendFunc(&blend, NVN_BLEND_FUNC_SRC_ALPHA, NVN_BLEND_FUNC_ONE_MINUS_SRC_ALPHA,
                                 NVN_BLEND_FUNC_ONE, NVN_BLEND_FUNC_ONE_MINUS_SRC_ALPHA);
    g.nvn.BlendStateSetBlendEquation(&blend, NVN_BLEND_EQUATION_ADD, NVN_BLEND_EQUATION_ADD);
    NVNcolorState color;
    g.nvn.ColorStateSetDefaults(&color);
    g.nvn.ColorStateSetBlendEnable(&color, 0, true);
    NVNchannelMaskState mask;
    g.nvn.ChannelMaskStateSetDefaults(&mask);
    NVNpolygonState polygon;
    g.nvn.PolygonStateSetDefaults(&polygon);
    g.nvn.PolygonStateSetCullFace(&polygon, NVN_FACE_NONE);
    g.nvn.PolygonStateSetPolygonMode(&polygon, NVN_POLYGON_MODE_FILL);
    NVNdepthStencilState depth;
    g.nvn.DepthStencilStateSetDefaults(&depth);
    NVNmultisampleState multisample;
    g.nvn.MultisampleStateSetDefaults(&multisample);

    NVNcommandBuffer* commands = &g.commands;
    g.nvn.CommandBufferBindBlendState(commands, &blend);
    g.nvn.CommandBufferBindColorState(commands, &color);
    g.nvn.CommandBufferBindChannelMaskState(commands, &mask);
    g.nvn.CommandBufferBindPolygonState(commands, &polygon);
    g.nvn.CommandBufferBindDepthStencilState(commands, &depth);
    g.nvn.CommandBufferBindMultisampleState(commands, &multisample);
    g.nvn.CommandBufferBindVertexAttribState(commands, 3, g.attributes);
    g.nvn.CommandBufferBindVertexStreamState(commands, 1, &g.stream);
    g.nvn.CommandBufferBindProgram(commands, &g.program,
                                   NVN_SHADER_STAGE_VERTEX_BIT | NVN_SHADER_STAGE_FRAGMENT_BIT);
    g.nvn.CommandBufferSetTexturePool(commands, &g.texturePool);
    g.nvn.CommandBufferSetSamplerPool(commands, &g.samplerPool);
}

// Makes room in every frame for this many vertex and index bytes. Frames that
// grew apart left each other holes too small to grow into, and the one that
// could not grow skipped every other frame (the menu flickered): they grow
// together, from their merged memory, or keep their size.
bool reserve(size_t vertexBytes, size_t indexBytes) {
    if (vertexBytes <= g.vertices && indexBytes <= g.indices) return true;
    // Some room to spare, so a growing menu does not grow them every frame.
    const size_t vertices = std::max(g.vertices, align_up(vertexBytes + vertexBytes / 2, GrowStep));
    const size_t indices = std::max(g.indices, align_up(indexBytes + indexBytes / 2, GrowStep));
    const size_t previousVertices = g.vertices, previousIndices = g.indices;
    wait_frames();
    for (Frame& frame : g.frames) release_frame(frame);
    if (allocate_frames(vertices, indices)) return true;
    // The memory just released is still free: the frames get it back.
    if (!allocate_frames(previousVertices, previousIndices)) g.failed = true;
    return false;
}

// Records the draw lists into the frame's memory and submits them on the queue.
void render(NVNqueue* queue, Frame& frame, NVNtexture* target, const NVNrectangle& area,
            ImDrawData* draw) {
    const size_t vertexBytes = size_t(draw->TotalVtxCount) * sizeof(ImDrawVert);
    const size_t indexBytes = size_t(draw->TotalIdxCount) * sizeof(ImDrawIdx);
    if (draw->CmdListsCount == 0 || !reserve(vertexBytes, indexBytes)) return;

    uint8_t* uniforms = frame.memory + CommandSize;
    uint8_t* vertices = uniforms + UniformSize;
    uint8_t* indices = vertices + g.vertices;
    const NVNbufferAddress base = g.nvn.MemoryPoolGetBufferAddress(&frame.pool);
    const NVNbufferAddress uniformAddress = base + CommandSize;
    const NVNbufferAddress vertexAddress = uniformAddress + UniformSize;
    const NVNbufferAddress indexAddress = vertexAddress + g.vertices;

    // Column-major orthographic projection of ImGui's display rectangle.
    const float left = draw->DisplayPos.x, top = draw->DisplayPos.y;
    const float width = draw->DisplaySize.x, height = draw->DisplaySize.y;
    const float projection[16] = {
        2.f / width, 0, 0, 0,
        0, -2.f / height, 0, 0,
        0, 0, -0.5f, 0,
        -(2 * left + width) / width, (2 * top + height) / height, 0.5f, 1,
    };
    std::memcpy(uniforms, projection, sizeof(projection));

    NVNcommandBuffer* commands = &g.commands;
    g.nvn.CommandBufferAddCommandMemory(commands, &frame.pool, 0, CommandSize);
    g.nvn.CommandBufferAddControlMemory(commands, frame.control, ControlSize);
    g.nvn.CommandBufferBeginRecording(commands);
    g.nvn.CommandBufferSetRenderTargets(commands, 1, &target, nullptr, nullptr, nullptr);
    g.nvn.CommandBufferSetViewport(commands, area.x, area.y, area.width, area.height);
    bind_states();
    g.nvn.CommandBufferBindUniformBuffer(commands, NVN_SHADER_STAGE_VERTEX, 0, uniformAddress, UniformSize);

    // Scissors are in window coordinates, which start at the bottom in the
    // lower-left origin mode.
    const bool lowerLeft = g.originMode == NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT;
    size_t vertexOffset = 0, indexOffset = 0;
    ImTextureID bound = ImTextureID_Invalid;
    for (const ImDrawList* list : draw->CmdLists) {
        const size_t listVertices = size_t(list->VtxBuffer.Size) * sizeof(ImDrawVert);
        const size_t listIndices = size_t(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
        std::memcpy(vertices + vertexOffset, list->VtxBuffer.Data, listVertices);
        std::memcpy(indices + indexOffset, list->IdxBuffer.Data, listIndices);
        g.nvn.CommandBufferBindVertexBuffer(commands, 0, vertexAddress + vertexOffset, listVertices);
        for (const ImDrawCmd& command : list->CmdBuffer) {
            if (command.UserCallback) {
                if (command.UserCallback != ImDrawCallback_ResetRenderState)
                    command.UserCallback(list, &command);
                continue;
            }
            const float x0 = std::max(command.ClipRect.x - left, 0.f);
            const float y0 = std::max(command.ClipRect.y - top, 0.f);
            const float x1 = std::min(command.ClipRect.z - left, width);
            const float y1 = std::min(command.ClipRect.w - top, height);
            if (x1 <= x0 || y1 <= y0) continue;
            const int scissorY = lowerLeft ? area.y + int(height - y1) : area.y + int(y0);
            g.nvn.CommandBufferSetScissor(commands, area.x + int(x0), scissorY, int(x1 - x0), int(y1 - y0));
            const ImTextureID texture = command.GetTexID();
            if (texture != bound) {
                bound = texture;
                g.nvn.CommandBufferBindTexture(commands, NVN_SHADER_STAGE_FRAGMENT, 0, texture);
            }
            g.nvn.CommandBufferDrawElementsBaseVertex(
                commands, NVN_DRAW_PRIMITIVE_TRIANGLES,
                sizeof(ImDrawIdx) == 2 ? NVN_INDEX_TYPE_UNSIGNED_SHORT : NVN_INDEX_TYPE_UNSIGNED_INT,
                int(command.ElemCount), indexAddress + indexOffset + command.IdxOffset * sizeof(ImDrawIdx),
                int(command.VtxOffset));
        }
        vertexOffset += listVertices;
        indexOffset += listIndices;
    }

    if (g.gameTexturePool) g.nvn.CommandBufferSetTexturePool(commands, g.gameTexturePool);
    if (g.gameSamplerPool) g.nvn.CommandBufferSetSamplerPool(commands, g.gameSamplerPool);
    const NVNcommandHandle handle = g.nvn.CommandBufferEndRecording(commands);
    g.nvn.QueueSubmitCommands(queue, 1, &handle);
    g.nvn.QueueFenceSync(queue, &frame.sync, NVN_SYNC_CONDITION_ALL_GPU_COMMANDS_COMPLETE, 0);
    frame.pending = true;
}

const Window* find_window(const NVNwindow* window) {
    for (const Window& entry : g.windows)
        if (entry.window == window) return &entry;
    return nullptr;
}

void draw_frame(NVNqueue* queue, NVNwindow* window, int index) {
    if (g.failed || !modrelay::imgui::context::has_callbacks() || !g.device) return;
    const Window* entry = find_window(window);
    if (!entry || index < 0 || index >= entry->count) return;
    if (!ImGui::GetCurrentContext()) {
        // Without memory yet (the mod's zone may come later), try again next frame.
        if (!imgui_memory::acquire()) {
            g.failed = imgui_memory::unavailable();
            return;
        }
        if (!initialize()) {
            g.failed = true;
            return;
        }
    }
    NVNtexture* target = entry->textures[index];
    NVNrectangle area{};
    g.nvn.WindowGetCrop(window, &area);
    if (area.width <= 0 || area.height <= 0)
        area = {0, 0, g.nvn.TextureGetWidth(target), g.nvn.TextureGetHeight(target)};

    Frame& frame = g.frames[g.frame++ % FrameCount];
    if (frame.pending) {
        const NVNsyncWaitResult wait = g.nvn.SyncWait(&frame.sync, FrameWait);
        if (wait == NVN_SYNC_WAIT_RESULT_TIMEOUT_EXPIRED || wait == NVN_SYNC_WAIT_RESULT_FAILED) return;
        frame.pending = false;
    }

    const uint64_t now = modrelay::platform::ticks();
    const float delta = float(now - g.lastTick) / 19'200'000.f;
    g.lastTick = now;
    ImDrawData* draw = modrelay::imgui::context::frame(float(area.width), float(area.height),
                                                       1.5f * float(area.height) / 720.f, delta,
                                                       modrelay::imgui::nx::read_input());
    update_textures(draw);
    render(queue, frame, target, area, draw);
}

// Wrappers handed to the game.

NVNboolean device_initialize(NVNdevice* device, const NVNdeviceBuilder* builder) {
    const NVNboolean result = g.deviceInitialize(device, builder);
    if (result && !g.device) g.device = device;
    return result;
}

void set_window_origin_mode(NVNdevice* device, NVNwindowOriginMode mode) {
    g.setWindowOriginMode(device, mode);
    if (device == g.device) g.originMode = mode;
}

void window_builder_set_textures(NVNwindowBuilder* builder, int count, NVNtexture* const* textures) {
    g.windowBuilderSetTextures(builder, count, textures);
    g.builder = builder;
    g.builderCount = count < MaxWindowTextures ? count : MaxWindowTextures;
    for (int i = 0; i < g.builderCount; ++i) g.builderTextures[i] = textures[i];
}

NVNboolean window_initialize(NVNwindow* window, const NVNwindowBuilder* builder) {
    const NVNboolean result = g.windowInitialize(window, builder);
    if (!result || builder != g.builder) return result;
    Window* slot = nullptr;
    for (Window& entry : g.windows)
        if (entry.window == window || (!slot && !entry.window)) slot = &entry;
    if (slot) {
        slot->window = window;
        slot->count = g.builderCount;
        std::memcpy(slot->textures, g.builderTextures, sizeof(slot->textures));
    }
    return result;
}

void set_texture_pool(NVNcommandBuffer* commands, const NVNtexturePool* pool) {
    g.gameTexturePool = pool;
    g.setTexturePool(commands, pool);
}

void set_sampler_pool(NVNcommandBuffer* commands, const NVNsamplerPool* pool) {
    g.gameSamplerPool = pool;
    g.setSamplerPool(commands, pool);
}

void present_texture(NVNqueue* queue, NVNwindow* window, int index) {
    draw_frame(queue, window, index);
    g.presentTexture(queue, window, index);
}

PFNNVNGENERICFUNCPTRPROC get_proc(const NVNdevice* device, const char* name);

template<class Function>
bool wrap(const char* name, const char* expected, PFNNVNGENERICFUNCPTRPROC& proc, Function& original,
          Function replacement) {
    if (std::strcmp(name, expected) != 0) return false;
    original = reinterpret_cast<Function>(proc);
    proc = reinterpret_cast<PFNNVNGENERICFUNCPTRPROC>(replacement);
    return true;
}

// Swaps the watched entry points for their wrappers.
PFNNVNGENERICFUNCPTRPROC intercept(const char* name, PFNNVNGENERICFUNCPTRPROC proc) {
    if (!proc || !name) return proc;
    wrap(name, "nvnDeviceGetProcAddress", proc, g.getProc, &get_proc) ||
        wrap(name, "nvnDeviceInitialize", proc, g.deviceInitialize, &device_initialize) ||
        wrap(name, "nvnDeviceSetWindowOriginMode", proc, g.setWindowOriginMode, &set_window_origin_mode) ||
        wrap(name, "nvnWindowBuilderSetTextures", proc, g.windowBuilderSetTextures,
             &window_builder_set_textures) ||
        wrap(name, "nvnWindowInitialize", proc, g.windowInitialize, &window_initialize) ||
        wrap(name, "nvnCommandBufferSetTexturePool", proc, g.setTexturePool, &set_texture_pool) ||
        wrap(name, "nvnCommandBufferSetSamplerPool", proc, g.setSamplerPool, &set_sampler_pool) ||
        wrap(name, "nvnQueuePresentTexture", proc, g.presentTexture, &present_texture);
    return proc;
}

PFNNVNGENERICFUNCPTRPROC get_proc(const NVNdevice* device, const char* name) {
    return intercept(name, g.getProc(device, name));
}

bool g_installed;

// In a recompiled game the hook runs from the start: it waits for install().
struct BootstrapLoader : modrelay::platform::ImportHook<BootstrapLoader> {
    static PFNNVNGENERICFUNCPTRPROC Callback(const char* name) {
        return g_installed ? intercept(name, Orig(name)) : Orig(name);
    }
};

}

namespace modrelay::imgui {

void install() {
    if (g_installed) return;
    g_installed = true;
#ifdef MODRELAY_RECOMP
    MODRELAY_RECOMP_INSTALL_IMPORT(BootstrapLoader, "nvnBootstrapLoader");
#else
    if (const uintptr_t loader = nx::find_symbol("nvnBootstrapLoader"))
        BootstrapLoader::InstallAtPtr(loader);
#endif
    nx::install_input();
}

}
