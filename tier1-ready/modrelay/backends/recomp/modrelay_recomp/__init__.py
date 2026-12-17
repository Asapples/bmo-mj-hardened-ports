"""ModRelay recompilation toolkit: applies a mod's modrelay-patch.json to a game
before it is recompiled. See ../README.md."""
from . import ctr, patchfile, switch
from .integration import c_header


def apply(patch_dir, game_dir, out_dir, bases=None):
    """Applies the patch folder to the game's files and returns the integration report.

    Switch: game_dir is the exefs, bases maps module names to load addresses.
    3DS: game_dir holds code.bin (and the original exheader.bin); bases is unused.
    """
    description = patchfile.load(patch_dir)
    if description['platform'] == 'switch':
        return switch.apply(description, patch_dir, game_dir, bases or {}, out_dir)
    return ctr.apply(description, patch_dir, game_dir, out_dir)


__all__ = ['apply', 'c_header', 'ctr', 'patchfile', 'switch']
