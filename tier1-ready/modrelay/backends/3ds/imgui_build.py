"""Compiles the SDK's ImGui for a 3DS mod: ARM11 with its VFP, no exceptions,
drawn by the GPU (backends/3ds/imgui).

    from imgui_build import compile_imgui, linker_sections
    objects = compile_imgui(devkitarm, build_dir)

The objects are named imgui*.o, so a linker script can place them, with the C
library they need, in a range of their own (see linker_sections). They hold
the game's Hub too (include/modrelay/ui/game_hub.hpp) and its text face; the
linker drops them when the mod does not draw it. A mod's own sources for the
Hub (its style) are compiled the same way: compile_imgui(..., sources={name:
path}, includes=[...]).
"""
from pathlib import Path
import subprocess

SDK = Path(__file__).resolve().parents[2]
IMGUI = SDK / 'host/third_party/imgui'
SHADER = SDK / 'backends/3ds/imgui/imgui.v.pica'
SOURCES = {
    'imgui_core': IMGUI / 'imgui.cpp',
    'imgui_draw': IMGUI / 'imgui_draw.cpp',
    'imgui_tables': IMGUI / 'imgui_tables.cpp',
    'imgui_widgets': IMGUI / 'imgui_widgets.cpp',
    'imgui_context': SDK / 'src/imgui/context.cpp',
    'imgui_input': SDK / 'src/imgui/input.cpp',
    'imgui_memory': SDK / 'src/imgui/memory.cpp',
    'imgui_test_window': SDK / 'src/imgui/test_window.cpp',
    'imgui_3ds': SDK / 'backends/3ds/imgui/imgui_3ds.cpp',
    # ZL, ZR and the C-stick, which mods read too (modrelay/extra_pad.h).
    'imgui_extra_pad': SDK / 'backends/3ds/extra_pad.c',
    'imgui_newlib': SDK / 'backends/3ds/imgui/newlib.c',
    'imgui_fonts': SDK / 'backends/3ds/imgui/fonts.S',
    # The game's Hub, and the SDK's C it reads and changes the options with.
    'imgui_ui_document': SDK / 'src/ui/document.cpp',
    'imgui_ui_options_view': SDK / 'src/ui/options_view.cpp',
    'imgui_ui_game_hub': SDK / 'src/ui/game_hub.cpp',
    'imgui_ui_game_hub_c': SDK / 'src/ui/game_hub_c.cpp',
    'imgui_ui_game_style': SDK / 'src/ui/game_style.cpp',
    'imgui_options': SDK / 'src/options.c',
    'imgui_chat': SDK / 'src/chat.c',
    # The remote Hub's block (modrelay/remote.h), which the game's Hub drives.
    'imgui_remote': SDK / 'src/remote.c',
    # libctru's GPU helpers, built soft-float like the mods (third_party/libctru).
    'imgui_ctru_gpu': SDK / 'third_party/libctru/gpu.c',
    'imgui_ctru_shbin': SDK / 'third_party/libctru/shbin.c',
    'imgui_ctru_shader': SDK / 'third_party/libctru/shaderProgram.c',
}
# softfp: VFP instructions with the integer calling convention, which links
# with the mods' soft-float objects. Memory comes from the mod's zone only.
C_FLAGS = ['-march=armv6k', '-mtune=mpcore', '-marm', '-mfloat-abi=softfp', '-mfpu=vfp', '-Os',
           '-ffunction-sections', '-fdata-sections', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables']
FLAGS = [*C_FLAGS, '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-std=gnu++20',
         '-DIMGUI_DISABLE_FILE_FUNCTIONS', '-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS',
         '-DIMGUI_DISABLE_DEFAULT_ALLOCATORS', '-DIMGUI_DISABLE_DEBUG_TOOLS', '-DMODRELAY_IMGUI_HEAP=0',
         # The Hub reads profiles of this size at most (a 3DS mod's is under 20 KiB).
         '-DMODRELAY_HUB_NODES=1536', '-DMODRELAY_HUB_STRINGS=0x8000',
         # No assertion: a mod has nowhere to report one, and it saves code.
         '-DIM_ASSERT(_EXPR)=((void)0)']


def compile_shader(devkitarm, output):
    """imgui.v.pica through picasso, as kImguiShader in output/imgui_shader.h."""
    binary = output / 'imgui.shbin'
    header = output / 'imgui_shader.h'
    if header.is_file() and header.stat().st_mtime >= SHADER.stat().st_mtime:
        return
    picasso = Path(devkitarm).parent / 'tools/bin/picasso.exe'
    subprocess.run([str(picasso), '-o', str(binary), str(SHADER)], check=True)
    data = binary.read_bytes()
    rows = ',\n'.join('    ' + ', '.join(f'0x{b:02x}' for b in data[i:i + 16]) for i in range(0, len(data), 16))
    header.write_text('// Built from imgui.v.pica by picasso.\n'
                      f'alignas(4) static const unsigned char kImguiShader[{len(data)}] = {{\n{rows}\n}};\n',
                      encoding='utf-8')


def compile_imgui(devkitarm, build_dir, sources=None, includes=(), defines=()):
    """Builds the objects into build_dir/imgui and returns their paths.
    sources: the mod's own, {name: path}, compiled as ImGui's (imgui_<name>.o)
    with these include directories as well. defines: NAME=VALUE for every
    object, as the mod's own code has them (MODRELAY_CHAT=1)."""
    devkitarm = Path(devkitarm)
    # Absolute: each object is compiled from its source's folder.
    output = Path(build_dir).resolve() / 'imgui'
    output.mkdir(parents=True, exist_ok=True)
    compile_shader(devkitarm, output)
    gxx = devkitarm / 'bin/arm-none-eabi-g++.exe'
    gcc = devkitarm / 'bin/arm-none-eabi-gcc.exe'
    extra = [Path(i) for i in includes]
    includes = [SDK / 'include', SDK / 'src', SDK / 'backends/3ds', IMGUI, devkitarm.parent / 'libctru/include', output,
                *extra]
    headers = [*IMGUI.glob('*.h'), *(SDK / 'src/imgui').glob('*.hpp'), *(SDK / 'include/modrelay').rglob('*.h*'),
               output / 'imgui_shader.h', SDK / 'backends/3ds/imgui/Manrope-subset.ttf',
               *(header for i in extra for header in i.glob('*.h*'))]
    newest = max(header.stat().st_mtime for header in headers)
    # Other defines than the last build's rebuild everything.
    defines = ['-D' + define for define in defines]
    stamp = output / 'defines.txt'
    if not stamp.is_file() or stamp.read_text(encoding='utf-8') != ' '.join(defines):
        newest = float('inf')
    every = {**SOURCES, **{'imgui_' + name: Path(path) for name, path in (sources or {}).items()}}
    objects = []
    for name, source in every.items():
        obj = output / (name + '.o')
        if not obj.is_file() or obj.stat().st_mtime < max(source.stat().st_mtime, newest):
            compiler, flags = (gcc, C_FLAGS) if source.suffix in ('.c', '.S') else (gxx, FLAGS)
            # From the source's folder: fonts.S finds its typeface there.
            subprocess.run([str(compiler), *flags, *defines, *('-I' + str(i) for i in includes), '-c', str(source),
                            '-o', str(obj)], check=True, cwd=source.parent)
        objects.append(str(obj))
    stamp.write_text(' '.join(defines), encoding='utf-8')
    return objects


def linker_sections(region):
    """Linker script sections putting ImGui and the C library it uses in a
    memory region: code, then initialised data from the next page, then zeroed
    data. A loader that maps the region as data (Luma3DS) makes only the code's
    pages executable: mr_imgui_code_start, mr_imgui_code_size (whole pages).
    The region's image is .imgui and .imgui_data together."""
    # libgcc stays with the mod's own code, which also calls it.
    members = ['*imgui*.o', '*libc.a:*', '*libm.a:*']
    code = ' '.join(f'{m}(.text* .rodata*)' for m in members)
    data = ' '.join(f'{m}(.data*)' for m in members)
    zeroed = ' '.join(f'{m}(.bss* COMMON)' for m in members)
    return (f'    .imgui : {{ {code} }} > {region}\n'
            f'    .imgui_data ALIGN(0x1000) : {{ {data} }} > {region}\n'
            f'    .imgui_bss (NOLOAD) : {{ {zeroed} }} > {region}\n'
            '    mr_imgui_code_start = ADDR(.imgui);\n'
            '    mr_imgui_code_size = ALIGN(SIZEOF(.imgui), 0x1000);\n')
