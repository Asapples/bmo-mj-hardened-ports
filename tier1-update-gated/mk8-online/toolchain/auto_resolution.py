"""Start integrated GPUs with dynamic resolution until the player chooses one (runtime only).

MK8 advances its world one step per frame: below 60 FPS the race plays in slow motion (Time Trial at ~22 FPS shows
the same race clock at the same frame as at 60 FPS). The default internal resolution is Match display, which an
integrated GPU often cannot hold at 60 on a 1080p screen. Dynamic resolution (output_scale.c) lowers the render scale
in steps while frames run long and raises it again with headroom.

When the GPU is integrated and mk8d.ini has no "resolution" line yet (the launcher writes only the settings the
player changed, so the line means a choice was made), the session starts with Dynamic; game.log says so. The game
writes the setting with its others when it saves them, so the choice shows in the launcher and the F1 menu, where it
can be changed. A resolution the player chose, Match display included, is always kept.
"""

CHOSEN = '        else if (!strcmp(key, "resolution")) {\n'
CHOSEN_NEW = CHOSEN + '            mk8_resolution_chosen = true;  // MK8 (toolchain/auto_resolution.py)\n'
FLAG = ('#include <stdbool.h>\n'
        'bool mk8_resolution_chosen;  // MK8 (toolchain/auto_resolution.py): mk8d.ini had a "resolution" line\n')
DEVICE = '    LOG("[vk] using %s\\n", g_vk.props.deviceName);\n'
# Before the "[vk] using" line: vulkan_driver_log.py keeps its driver report right after that line. The settings
# flag is a weak reference, so a test that compiles device.c without settings.c still links (and changes nothing).
DEVICE_NEW = '''    {  // MK8 (toolchain/auto_resolution.py): integrated GPUs start with dynamic resolution until one is chosen
        extern bool mk8_resolution_chosen __attribute__((weak));
        bool chosen = &mk8_resolution_chosen ? mk8_resolution_chosen : true;
        if (!chosen && g_settings.res_mode == RES_MATCH &&
            g_vk.props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) {
            g_settings.res_mode = RES_DYNAMIC;
            LOG("[mk8] integrated GPU, no resolution chosen yet: dynamic resolution (Video settings)\\n");
        }
    }
''' + DEVICE


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Automatic resolution boundary changed: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    settings = runtime/'settings.c'
    settings.write_text(FLAG + replace(settings.read_text(encoding='utf-8'), CHOSEN, CHOSEN_NEW), encoding='utf-8')
    device = runtime/'nvn/vulkan/device.c'
    device.write_text(replace(device.read_text(encoding='utf-8'), DEVICE, DEVICE_NEW), encoding='utf-8')
