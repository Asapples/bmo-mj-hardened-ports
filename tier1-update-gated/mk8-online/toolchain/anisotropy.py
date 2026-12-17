"""Anisotropic filtering option for the game's textures (#311; runtime only, no guest code or ABI change).

The runtime already honours the anisotropy each NVN sampler asks for (`d->max_aniso`), but the road and track seen at
a grazing angle still blur in the distance. The Video option "Anisotropic filtering" (Game default, 2x, 4x, 8x, 16x;
settings_catalog.h, mk8d.ini `anisotropy`) raises the mipmapped, linearly filtered samplers to the chosen level:
- the target is fixed once, when the Vulkan device is created (after settings_load), from the option, the device's
  samplerAnisotropy feature and its maxSamplerAnisotropy limit, so every sampler of a session agrees (samplers are
  cached per descriptor: the option applies from the next start, as its menu row says);
- samplers that are not mipmapped (UI, post-processing), use nearest minification, or compare (shadow maps) keep the
  game's own settings, and a sampler already asking for more keeps its value.
"""

TARGET = ('// MK8 (toolchain/anisotropy.py, #311): the player\'s anisotropic filtering level, fixed when the device is created\n'
          'float mk8_anisotropy_target;\n')
SAMPLER = 'VkSampler vk_sampler(NvnSamplerDesc *d, int *locked_lod) {\n'
GAME = '    if (d->max_aniso > 1) { si.anisotropyEnable = VK_TRUE; si.maxAnisotropy = fminf(d->max_aniso, 16); }\n'
RAISE = GAME + '''    // MK8 (toolchain/anisotropy.py, #311): mipmapped, linearly minified, non-shadow samplers up to the player's level
    if (mk8_anisotropy_target > 1 && (mf == 3 || mf == 5) && !d->compare_mode &&
        (!si.anisotropyEnable || si.maxAnisotropy < mk8_anisotropy_target)) {
        si.anisotropyEnable = VK_TRUE;
        si.maxAnisotropy = mk8_anisotropy_target;
    }
'''
FEATURE = '    b->samplerAnisotropy = h->samplerAnisotropy;\n'
FIX = FEATURE + '''    {  // MK8 (toolchain/anisotropy.py, #311): the target for every sampler of this session
        extern float mk8_anisotropy_target;
        int level = g_settings.anisotropy;
        mk8_anisotropy_target = h->samplerAnisotropy && level > 1
            ? fminf((float)level, g_vk.props.limits.maxSamplerAnisotropy) : 0;
        if (level > 1)
            LOG("[mk8] anisotropic filtering %.0fx (asked %dx, GPU limit %.0fx)\\n", mk8_anisotropy_target, level,
                h->samplerAnisotropy ? g_vk.props.limits.maxSamplerAnisotropy : 0.f);
    }
'''


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Anisotropic filtering boundary changed: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    textures = runtime/'nvn/vulkan/textures.c'
    text = textures.read_text(encoding='utf-8')
    text = replace(text, SAMPLER, TARGET + SAMPLER)
    textures.write_text(replace(text, GAME, RAISE), encoding='utf-8')
    device = runtime/'nvn/vulkan/device.c'
    device.write_text(replace(device.read_text(encoding='utf-8'), FEATURE, FIX), encoding='utf-8')
