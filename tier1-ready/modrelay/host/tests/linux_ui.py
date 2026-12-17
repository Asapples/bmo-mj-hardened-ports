"""Isolated SDL/OpenGL smoke tests; never interacts with the user's desktop."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

launcher, loopback, fixture = map(lambda s: str(Path(s).resolve()), sys.argv[1:])
with tempfile.TemporaryDirectory(prefix='modrelay-ui-') as temporary:
    env = dict(os.environ, LIBGL_ALWAYS_SOFTWARE='1', SDL_AUDIODRIVER='dummy',
               XDG_CONFIG_HOME=temporary, MODRELAY_UI_TEST_FRAMES='120', MODRELAY_FIXTURE_SECONDS='5')
    for name, argv in (
        ('loopback', [loopback]),
        ('launcher', [launcher]),
        ('hub', [launcher, '--launch', fixture, '--', '--hold', 'two words', '$literal']),
    ):
        with subprocess.Popen(argv, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True) as app:
            time.sleep(.5)
            try:
                from PIL import ImageGrab
                folder = Path.cwd()/'ui-captures'
                folder.mkdir(exist_ok=True)
                ImageGrab.grab().save(folder/f'{name}.png')
            except ImportError:
                pass
            out, err = app.communicate(timeout=15)
            assert app.returncode == 0, (name, app.returncode, out, err)
            assert 'imgui-error' not in err and 'imgui-error' not in out, (name, out, err)
            print(name, 'SDL/OpenGL init, fonts, rendering and shutdown: OK')
    for argv, expected in (([launcher, '--pid', '0'], 2),
                           ([launcher, '--pid', '99999999'], 1),
                           ([launcher, '--launch', '/nonexistent/modrelay-test'], 1),
                           ([launcher, '--remote'], 2),
                           ([launcher, '--remote', '--pid', '0'], 2),
                           ([launcher, '--remote', '--pid', '99999999'], 1),
                           ([launcher, '--remote', '--launch', '/nonexistent/modrelay-test'], 1)):
        run = subprocess.run(argv, env=env, capture_output=True, text=True, timeout=5)
        assert run.returncode == expected, (argv, run.returncode, run.stderr)
    print('Launcher argument forwarding (with --remote), inaccessible PID and failed launch: OK')
