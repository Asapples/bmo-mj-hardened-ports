"""Check the native Nextendo slot against a private Linux Secret Service."""
import ctypes.util
import os
from pathlib import Path
import secrets
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
LINUX = sys.platform.startswith('linux')

HARNESS = r'''
#include <assert.h>
#include <string.h>
#include "net/secure_store.h"

bool mk8_nextendo_forget_saved(void);

int main(int argc,char **argv) {
    assert(argc>=2);
    char token[600];
    if (!strcmp(argv[1],"set")) assert(argc==3 && secure_set("refresh_token",argv[2]));
    else if (!strcmp(argv[1],"memory")) {
        assert(argc==3);
        secure_set("refresh_token",argv[2]);
        assert(secure_get("refresh_token",token,sizeof token) && !strcmp(token,argv[2]));
    } else if (!strcmp(argv[1],"get")) {
        assert(argc==3 && secure_get("refresh_token",token,sizeof token) && !strcmp(token,argv[2]));
    } else if (!strcmp(argv[1],"clear")) assert(mk8_nextendo_forget_saved());
    else assert(!secure_get("refresh_token",token,sizeof token));
}
'''


def run_with_fresh_slot(exe, target, *args):
    fd = os.memfd_create('mk8-keyring-fixture', os.MFD_CLOEXEC)
    try:
        os.fchmod(fd, 0o600)
        os.ftruncate(fd, 600)
        env = dict(os.environ, MK8_NEXTENDO_SESSION=f'/proc/{os.getpid()}/fd/{fd}',
                   MK8_NEXTENDO_CREDENTIAL=target)
        env.pop('RECOMP_NEXTENDO_API', None)
        env.pop('LARECOMP_GAME_LIB', None)
        subprocess.run([exe, *args], check=True, env=env, timeout=10)
        return os.pread(fd, 1, 0)
    finally:
        os.close(fd)


def exercise_service(exe):
    daemon = subprocess.Popen(['gnome-keyring-daemon', '--foreground', '--components=secrets', '--unlock'],
                              stdin=subprocess.PIPE, stdout=subprocess.DEVNULL)
    try:
        daemon.stdin.write(b'mk8-keyring-test-password\n')
        daemon.stdin.close()
        for _ in range(60):
            probe = subprocess.run(['gdbus', 'call', '--session', '--dest', 'org.freedesktop.DBus',
                                    '--object-path', '/org/freedesktop/DBus', '--method',
                                    'org.freedesktop.DBus.NameHasOwner', 'org.freedesktop.secrets'],
                                   capture_output=True, text=True, check=True, timeout=3)
            if 'true' in probe.stdout:
                break
            assert daemon.poll() is None, 'Private Secret Service exited'
            time.sleep(.1)
        else:
            raise AssertionError('Private Secret Service did not start')

        target = 'MK8-online/Nextendo/v1/' + secrets.token_hex(32)
        other = 'MK8-online/Nextendo/v1/' + secrets.token_hex(32)
        try:
            run_with_fresh_slot(exe, target, 'set', 'synthetic-initial')
            assert run_with_fresh_slot(exe, target, 'get', 'synthetic-initial') == b's'
            run_with_fresh_slot(exe, other, 'absent')
            run_with_fresh_slot(exe, target, 'set', 'synthetic-replacement')
            assert run_with_fresh_slot(exe, target, 'get', 'synthetic-replacement') == b's'
        finally:
            run_with_fresh_slot(exe, target, 'clear')
        run_with_fresh_slot(exe, target, 'absent')
    finally:
        daemon.terminate()
        try:
            daemon.wait(timeout=5)
        except subprocess.TimeoutExpired:
            daemon.kill()
            daemon.wait()


@unittest.skipUnless(LINUX and shutil.which('cc'), 'Linux and a C compiler are required')
class LinuxNextendoKeyringTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='mk8-keyring-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / 'source.c'
        self.exe = self.root / 'session'
        self.source.write_text(HARNESS, encoding='utf-8')
        net = self.root / 'net'
        net.mkdir()
        # Only the existing secure_store ABI is needed by this isolated host-side test.
        (net / 'secure_store.h').write_text('''#include <stdbool.h>
#include <stddef.h>
bool secure_set(const char *,const char *);
bool secure_get(const char *,char *,size_t);
void secure_del(const char *);
''', encoding='utf-8')
        runtime = ROOT / 'runtime/mk8/net'
        subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-pthread', '-I', str(self.root),
                        str(self.source), str(runtime / 'nextendo_session.c'), str(runtime / 'nextendo_keyring.c'),
                        '-ldl', '-o', str(self.exe)], check=True)

    def test_session_without_keyring(self):
        from unittest.mock import patch
        env = {key: value for key, value in os.environ.items()
               if key not in {'DBUS_SESSION_BUS_ADDRESS', 'XDG_RUNTIME_DIR'}}
        target = 'MK8-online/Nextendo/v1/' + secrets.token_hex(32)
        with patch.dict(os.environ, env, clear=True):
            self.assertEqual(run_with_fresh_slot(self.exe, target, 'memory', 'synthetic-only'), b's')
            run_with_fresh_slot(self.exe, target, 'clear')
            run_with_fresh_slot(self.exe, target, 'absent')

    @unittest.skipUnless(LINUX and ctypes.util.find_library('secret-1') and all(
        shutil.which(tool) for tool in ('dbus-run-session', 'gdbus', 'gnome-keyring-daemon')),
        'libsecret and a test Secret Service are required')
    def test_restart_rotation_and_logout(self):
        env = dict(os.environ)
        for key in ('DBUS_SESSION_BUS_ADDRESS', 'GNOME_KEYRING_CONTROL'):
            env.pop(key, None)
        for var, folder in (('XDG_RUNTIME_DIR', 'run'), ('XDG_DATA_HOME', 'data'),
                            ('XDG_CONFIG_HOME', 'config'), ('XDG_CACHE_HOME', 'cache')):
            path = self.root / folder
            path.mkdir(mode=0o700)
            env[var] = str(path)
        subprocess.run(['dbus-run-session', '--', sys.executable, __file__, '--provider-test', str(self.exe)],
                       env=env, check=True, timeout=45)


if __name__ == '__main__':
    if sys.argv[1:2] == ['--provider-test']:
        exercise_service(sys.argv[2])
    else:
        unittest.main()
