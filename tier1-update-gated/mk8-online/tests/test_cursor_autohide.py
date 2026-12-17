"""Exercise the fullscreen cursor state machine with its environment overrides."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
from native import DEFAULT_COMPILER, cc, compiler_env

HARNESS = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
typedef uint64_t Uint64;
typedef unsigned SDL_MouseID, SDL_WindowID, SDL_WindowFlags;
typedef struct { unsigned flags; } SDL_Window;
typedef struct { unsigned windowID, which; } MouseEvent;
typedef struct { unsigned type; MouseEvent motion, button, wheel; } SDL_Event;
enum { SDL_EVENT_MOUSE_MOTION=1, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP,
       SDL_EVENT_MOUSE_WHEEL, SDL_TOUCH_MOUSEID };
enum { SDL_WINDOW_FULLSCREEN=1, SDL_WINDOW_INPUT_FOCUS=2, SDL_WINDOW_MOUSE_FOCUS=4 };
static Uint64 now;
static bool hidden;
static Uint64 SDL_GetTicks(void) { return now; }
static unsigned SDL_GetWindowFlags(SDL_Window *w) { return w->flags; }
static bool SDL_HideCursor(void) { hidden = true; return true; }
static bool SDL_ShowCursor(void) { hidden = false; return true; }
#include "fullscreen_cursor.inc"
int main(int argc, char **argv) {
    assert(argc == 2);
    const unsigned delay = (unsigned)atoi(argv[1]);
    SDL_Window window = {7};
    Mk8FullscreenCursor cursor = {0};
    now = delay ? delay - 1 : 10000;
    mk8_cursor_update(&cursor, &window, true);
    assert(!hidden);
    ++now;
    mk8_cursor_update(&cursor, &window, true);
    assert(hidden == (delay > 0));
    SDL_Event event = {.type=SDL_EVENT_MOUSE_MOTION, .motion={1, 0}};
    mk8_cursor_event(&cursor, 1, &event);
    mk8_cursor_update(&cursor, &window, true);
    assert(!hidden);
    window.flags &= ~SDL_WINDOW_FULLSCREEN;
    now += 10000;
    mk8_cursor_update(&cursor, &window, true);
    assert(!hidden);
}
"""


@unittest.skipUnless(DEFAULT_COMPILER.is_file(), 'Native compiler required')
class CursorAutohideTests(unittest.TestCase):
    def test_idle_motion_windowed_and_environment_overrides(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder)/'cursor.c'
            source.write_text(HARNESS, encoding='utf-8')
            exe = Path(folder)/('cursor.exe' if os.name == 'nt' else 'cursor')
            subprocess.run([*cc(), '-std=c11', '-Wall', '-Werror', '-I', ROOT/'runtime/mk8/ui',
                            source, '-o', exe], env=compiler_env(), check=True)
            for value, enabled, expected in [('', '1', 2000), ('100', '1', 100), ('100', '0', 0)]:
                with self.subTest(value=value, enabled=enabled):
                    subprocess.run([exe, str(expected)], env=dict(os.environ, MK8_CURSOR_AUTOHIDE=enabled,
                                   MK8_CURSOR_HIDE_MS=value), check=True, timeout=10)
