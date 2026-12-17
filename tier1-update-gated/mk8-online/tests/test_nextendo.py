"""Exercise the built native OAuth client with a loopback server, never real credentials."""
import base64
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import mmap
import os
from pathlib import Path
import queue
import secrets
import subprocess
import tempfile
import threading
import unittest
from urllib.parse import parse_qs, urlsplit, urlencode
from urllib.request import urlopen
from urllib.error import HTTPError

ROOT = Path(__file__).resolve().parents[1]


@unittest.skipUnless(os.name == 'nt', 'Windows runtime required')
class NextendoTests(unittest.TestCase):
    def test_launcher_account_snapshot(self):
        self.run_flow('launcher_snapshot')

    def test_windows_credential_outlives_launcher_slot(self):
        import sys
        sys.path.insert(0, str(ROOT / 'toolchain'))
        from native import DEFAULT_COMPILER, compiler_env
        from host import DEPS
        with tempfile.TemporaryDirectory(prefix='mk8-nextendo-vault-') as tmp:
            folder = Path(tmp)
            source = folder / 'vault.c'
            exe = folder / 'vault.exe'
            source.write_text(r'''
#include <assert.h>
#include <string.h>
#include "net/secure_store.h"
int main(int argc,char **argv) {
    assert(argc>=2);
    char value[600];
    if (!strcmp(argv[1],"set")) assert(argc==3 && secure_set("refresh_token",argv[2]));
    else if (!strcmp(argv[1],"get")) {
        assert(argc==3 && secure_get("refresh_token",value,sizeof value));
        assert(!strcmp(value,argv[2]));
    } else if (!strcmp(argv[1],"clear")) secure_del("refresh_token");
    else assert(!secure_get("refresh_token",value,sizeof value));
}
''', encoding='utf-8')
            env = compiler_env()
            env.pop('RECOMP_NEXTENDO_API', None)
            env['MK8_NEXTENDO_CREDENTIAL'] = 'MK8-online/Nextendo/v1/' + secrets.token_hex(32)
            subprocess.run([
                str(DEFAULT_COMPILER), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-UNDEBUG',
                '-I' + str(ROOT / 'upstream/smm2recomp/recomp/runtime'), '-L' + str(DEPS / 'lib'),
                str(source), str(ROOT / 'runtime/mk8/net/nextendo_session.c'),
                '-lwinpthread', '-ladvapi32', '-o', str(exe),
            ], check=True, env=env)

            def fresh_launcher(*args):
                name = 'Local\\MK8-Nextendo-' + secrets.token_hex(16)
                with mmap.mmap(-1, 600, tagname=name) as slot:
                    subprocess.run([exe, *args], cwd=folder,
                                   env=dict(env, MK8_NEXTENDO_SESSION=name), check=True, timeout=10)
                    return slot[0]

            try:
                fresh_launcher('set', 'synthetic-initial')
                self.assertEqual(fresh_launcher('get', 'synthetic-initial'), ord('s'))
                fresh_launcher('set', 'synthetic-replacement')
                self.assertEqual(fresh_launcher('get', 'synthetic-replacement'), ord('s'))
            finally:
                fresh_launcher('clear')
            self.assertEqual(fresh_launcher('absent'), 0)

    def run_flow(self, scenario, login_play=False):
        exe = os.environ.get('MK8_NEXTENDO_TEST_EXE')
        if not exe:
            candidate = json.loads((ROOT/'local/candidate.json').read_text())
            exe = candidate['executable']['path']
        self.assertTrue(Path(exe).is_file(), 'Build the runtime or set MK8_NEXTENDO_TEST_EXE')
        calls = []
        client_ids = []
        class Api(BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass
            def do_POST(self):
                client_ids.append(self.headers.get('X-Nextendo-Client-Id'))
                body = self.rfile.read(int(self.headers['Content-Length'])).decode()
                calls.append((self.path, parse_qs(body)))
                if scenario == 'legacy_token_path' and self.path == '/api/oauth/token':
                    self.send_response(404); self.end_headers(); return
                if scenario == 'server_error':
                    self.send_response(503); self.end_headers(); return
                payload = json.dumps({'access_token':'synthetic-access', 'refresh_token':'synthetic-refresh', 'expires_in':3600}).encode()
                self.send_response(200); self.send_header('Content-Length', str(len(payload))); self.end_headers(); self.wfile.write(payload)
            def do_GET(self):
                client_ids.append(self.headers.get('X-Nextendo-Client-Id'))
                calls.append((self.path, self.headers.get('Authorization')))
                if self.path == '/api/me':
                    if scenario == 'country_denied':
                        self.send_response(403); self.end_headers(); return
                    country = {'country_unset':'', 'country_invalid':'USA'}.get(scenario, 'BR')
                    payload = json.dumps({'account':{'country':country, 'username':'Player "One"'}}).encode()
                elif self.path == '/api/friends?images=0':
                    if scenario == 'social_denied':
                        self.send_response(403); self.end_headers(); return
                    entries = [{'pid':123, 'name':'Friend fixture', 'presence':{'status':2}}]
                    if scenario == 'social_success':
                        field = base64.b64encode(b'mode\0room\0').decode()
                        for pid, title, status, values in [(124, '0100152000022000', 2, field),
                                                          (125, '0100152000022000', 0, field),
                                                          (126, '0100000000000001', 2, field),
                                                          (127, '0100152000022000', 2, 'invalid%')]:
                            entries.append({'pid':pid, 'name':'Friend', 'presence':{
                                'status':status, 'app_id':title, 'app_field':values}})
                    if scenario == 'social_malformed': entries[0]['pid'] = -1
                    payload = json.dumps({'friends':entries, 'requests':[], 'sent':[]}).encode()
                elif self.path == '/api/my-lobby':
                    own_id = 'x'*64 if scenario == 'social_own_id_long' else 12
                    payload = json.dumps({'in_lobby':True,'lobby':{'id':own_id,'count':4,'max':12,'mode':'150 cc'}}).encode()
                elif self.path == '/api/status/live':
                    room = {'count':2,'max':12,'mode':'Worldwide race','kind':'mk8-world-race','state':'waiting'}
                    game = {'titles':['0100152000022000'],'players':[{},{}],'lobbies':[room]}
                    if scenario == 'social_success':
                        game['lobbies'] += [dict(room,id=room_id) for room_id in ('x'*63,'x'*64,42)]
                    if scenario == 'social_list_invalid': room['count']=99
                    if scenario == 'social_list_missing': game['titles']=['another-title']
                    payload = json.dumps({'games':[game]}).encode()
                else:
                    payload = json.dumps({'allow': True, 'nex_token': '' if scenario == 'no_nex' else 'synthetic-nex', 'pid':1800000001, 'username':'Fixture', 'expires_in':86400}).encode()
                self.send_response(200); self.send_header('Content-Length', str(len(payload))); self.end_headers(); self.wfile.write(payload)
        server = ThreadingHTTPServer(('127.0.0.1', 0), Api)
        thread = threading.Thread(target=server.serve_forever, daemon=True); thread.start()
        try:
            with tempfile.TemporaryDirectory(prefix='mk8-nextendo-') as tmp:
                folder = Path(tmp)
                (folder/'save.dat').write_bytes(b'preserve-me')
                env = dict(os.environ, MK8_NEXTENDO_TEST='1', RECOMP_NEXTENDO_API=f'http://127.0.0.1:{server.server_port}')
                env['MK8_MENU_PROTOTYPE'] = '0'
                env.pop('MK8_NEXTENDO_SOCIAL_TEST', None)
                if scenario.startswith('social_'):
                    del env['MK8_MENU_PROTOTYPE']
                    env['MK8_NEXTENDO_SOCIAL_TEST'] = '1'
                if scenario == 'disabled': env['MK8_NEXTENDO_TEST'] = '0'
                if scenario == 'launcher_snapshot':
                    env['MK8_NEXTENDO_SESSION'] = 'Local\\MK8-Nextendo-' + secrets.token_hex(16)
                    slot = mmap.mmap(-1, 600, tagname=env['MK8_NEXTENDO_SESSION'])
                    self.addCleanup(slot.close)
                command = ('--nextendo-launcher-login' if scenario == 'launcher_snapshot'
                           else '--nextendo-login-play' if login_play else '--nextendo-auth-test')
                proc = subprocess.Popen([exe, command], cwd=folder, env=env,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, creationflags=subprocess.CREATE_NO_WINDOW)
                try:
                    if scenario == 'disabled':
                        output, errors = proc.communicate(timeout=15)
                        self.assertNotEqual(proc.returncode, 0)
                        self.assertFalse(calls)
                        return
                    lines = queue.Queue()
                    def read_url():
                        for line in proc.stdout:
                            if '/oauth/authorize?' in line:
                                lines.put(line[line.index('http'):].strip()); return
                        lines.put('')
                    threading.Thread(target=read_url, daemon=True).start()
                    url = lines.get(timeout=15).strip()
                    params = parse_qs(urlsplit(url).query)
                    self.assertEqual(urlsplit(url).path, '/api/oauth/authorize')
                    self.assertTrue(url, 'Native probe ended before producing an authorization URL')
                    self.assertEqual(params['client_id'], ['nxc_5QmpWFAhTHSd'])
                    self.assertEqual(params['scope'], ['identity game.matchmaking friends'])
                    self.assertEqual(params['code_challenge_method'], ['S256'])
                    redirect = params['redirect_uri'][0]
                    self.assertEqual(urlsplit(redirect).hostname, '127.0.0.1')
                    reply = {'state': 'wrong' if scenario == 'wrong_state' else params['state'][0]}
                    reply.update({'error':'access_denied'} if scenario == 'denied' else {'code':'synthetic-code'})
                    try:
                        with urlopen(redirect+'?'+urlencode(reply), timeout=20) as response: response.read()
                    except HTTPError as error:
                        self.assertEqual(error.code, 400)
                    output, errors = proc.communicate(timeout=25)
                    if scenario == 'launcher_snapshot':
                        self.assertEqual(proc.returncode, 0, errors)
                        line = next(line for line in output.splitlines() if line.startswith('MK8 Nextendo snapshot '))
                        account = json.loads(line.removeprefix('MK8 Nextendo snapshot '))
                        self.assertEqual(account['username'], 'Player "One"')
                        self.assertTrue(account['signed_in'])
                        self.assertEqual(account['players'], 2)
                        self.assertEqual(account['rooms'][0], {'mode':'Worldwide race', 'state':'waiting', 'players':2, 'capacity':12})
                        self.assertNotIn('synthetic-access', output + errors)
                        self.assertEqual(slot[:600].split(b'\0', 1)[0], b'synthetic-refresh')
                        refreshed = subprocess.run([exe, '--nextendo-launcher-status'], cwd=folder, env=env,
                                                   capture_output=True, text=True, timeout=20, check=True,
                                                   creationflags=subprocess.CREATE_NO_WINDOW)
                        self.assertIn('"players":2', refreshed.stdout)
                        self.assertTrue(any(isinstance(entry, dict) and entry.get('grant_type') == ['refresh_token']
                                            for _, entry in calls))
                        self.assertFalse(any(path == '/api/nex-token' for path, _ in calls))
                        return
                    succeeded = scenario in ('success', 'legacy_token_path', 'social_success') or scenario.startswith('country_')
                    self.assertEqual(proc.returncode, 0 if succeeded else 2 if scenario == 'no_nex' or scenario.startswith('social_') else 1, errors)
                    if scenario.startswith('social_'):
                        if scenario == 'social_own_id_long': self.assertIn('lobby=0', output)
                        else: self.assertIn('lobby=1 in_lobby=1 players=4/12', output)
                        if scenario == 'social_success':
                            self.assertIn('Native friends: ok=1 count=5 same_game=2 with_values=1', output)
                            self.assertIn('friends=1 count=5', output)
                        elif scenario in ('social_denied','social_malformed'):
                            self.assertIn('Native friends: ok=0 count=0', output)
                            self.assertIn('friends=0 count=0', output)
                        else:
                            self.assertIn('friends=1 count=1', output)
                        listings = 'valid=1 rooms=1 players=2 ids=0'
                        if scenario == 'social_success': listings = 'valid=1 rooms=4 players=2 ids=2'
                        if scenario in ('social_list_invalid','social_list_missing'): listings = 'valid=0 rooms=0 players=0 ids=0'
                        self.assertIn('Listings: '+listings, output)
                        self.assertIn(('/api/status/live','Bearer synthetic-access'), calls)
                        self.assertIn(('/api/friends?images=0','Bearer synthetic-access'), calls)
                        self.assertIn(('/api/my-lobby','Bearer synthetic-access'), calls)
                    if succeeded: self.assertIn('BAAS adapter generated a token', output)
                    if scenario == 'success' or scenario.startswith('country_'):
                        self.assertEqual(calls.count(('/api/me', 'Bearer synthetic-access')), 1)
                        country = 'available' if scenario == 'success' else 'unavailable'
                        self.assertIn('account country: ' + country, errors + output)
                    if scenario == 'legacy_token_path':
                        self.assertEqual(calls[1][0], '/oauth/token')
                    if scenario == 'server_error':
                        self.assertEqual(len(calls), 1, 'Do not retry failed requests on a different endpoint')
                    if scenario in ('wrong_state', 'denied'):
                        self.assertFalse(calls)
                    else:
                        self.assertEqual(calls[0][0], '/api/oauth/token')
                        self.assertTrue(all(value == 'nxc_5QmpWFAhTHSd' for value in client_ids))
                        form = calls[0][1]
                        verifier = form['code_verifier'][0]
                        challenge = base64.urlsafe_b64encode(hashlib.sha256(verifier.encode()).digest()).rstrip(b'=').decode()
                        self.assertEqual(challenge, params['code_challenge'][0])
                        self.assertEqual(form['redirect_uri'], [redirect])
                        self.assertEqual(form['client_id'], params['client_id'])
                        self.assertNotIn('client_secret', form)
                        for secret in (verifier, 'synthetic-access', 'synthetic-refresh', 'synthetic-nex'):
                            self.assertNotIn(secret, output+errors)
                    self.assertEqual((folder/'save.dat').read_bytes(), b'preserve-me')
                    self.assertFalse((folder/'net').exists(), 'No token/key files may be created')
                    if login_play:
                        self.assertEqual({p.name for p in folder.iterdir()}, {'save.dat'},
                                         'Failed login must stop before game/data initialization')
                finally:
                    if proc.poll() is None: proc.kill(); proc.communicate()
        finally:
            server.shutdown(); server.server_close(); thread.join()

    def test_native_oauth_and_nex(self): self.run_flow('success')
    def test_country_is_optional(self):
        for scenario in ('country_unset', 'country_invalid', 'country_denied'):
            with self.subTest(scenario=scenario): self.run_flow(scenario)
    def test_social_snapshot_and_signout(self): self.run_flow('social_success')
    def test_social_permission_denied(self): self.run_flow('social_denied')
    def test_social_malformed_account(self): self.run_flow('social_malformed')
    def test_lobby_invalid_capacity(self): self.run_flow('social_list_invalid')
    def test_current_room_rejects_overlong_id(self): self.run_flow('social_own_id_long')
    def test_lobby_missing_game_not_empty_success(self): self.run_flow('social_list_missing')

    def test_legacy_token_path_only_after_not_found(self): self.run_flow('legacy_token_path')
    def test_rejects_wrong_state(self): self.run_flow('wrong_state')
    def test_denied_consent(self): self.run_flow('denied')
    def test_nex_failure_is_not_success(self): self.run_flow('no_nex')
    def test_server_error(self): self.run_flow('server_error')
    def test_disabled_by_default(self): self.run_flow('disabled')
    def test_login_play_stops_on_denial(self): self.run_flow('denied', login_play=True)
    def test_login_play_stops_without_nex(self): self.run_flow('no_nex', login_play=True)

    def test_session_reuse_rotation_expiry_and_transient_error_across_game_processes(self):
        import mmap
        import uuid
        exe = os.environ.get('MK8_NEXTENDO_TEST_EXE') or json.loads((ROOT/'local/candidate.json').read_text())['executable']['path']
        grants = []
        fault = None

        class Service(BaseHTTPRequestHandler):
            def log_message(self, *_): pass
            def reply(self, code, value):
                payload = json.dumps(value).encode()
                self.send_response(code)
                self.send_header('Content-Length', str(len(payload)))
                self.end_headers()
                self.wfile.write(payload)
            def do_POST(self):
                form = parse_qs(self.rfile.read(int(self.headers['Content-Length'])).decode())
                kind = form['grant_type'][0]
                grants.append((kind, form.get('refresh_token', [''])[0]))
                if kind == 'refresh_token' and fault:
                    return self.reply(fault, {'error': 'invalid_grant' if fault == 400 else 'temporarily_unavailable'})
                self.reply(200, {'access_token':'test-access', 'refresh_token':f'test-refresh-{len(grants)}', 'expires_in':3600})
            def do_GET(self):
                # Stop before game initialization, after proving whether the refresh succeeded.
                self.reply(503, {})

        server = ThreadingHTTPServer(('127.0.0.1', 0), Service)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        with tempfile.TemporaryDirectory() as tmp:
            def launch(name, browser):
                env = dict(os.environ, MK8_NEXTENDO_SESSION=name, MK8_NEXTENDO_TEST='1',
                           RECOMP_NEXTENDO_API=f'http://127.0.0.1:{server.server_port}')
                with subprocess.Popen([exe, '--nextendo-login-play'], cwd=tmp, env=env, text=True,
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as proc:
                    try:
                        if browser:
                            urls = queue.Queue()
                            def read_url():
                                urls.put(next((line for line in proc.stdout if '/oauth/authorize?' in line), ''))
                            threading.Thread(target=read_url, daemon=True).start()
                            url = urls.get(timeout=15)
                            self.assertIn('http://', url)
                            params = parse_qs(urlsplit(url[url.index('http://'):].strip()).query)
                            with urlopen(params['redirect_uri'][0]+'?'+urlencode({'state':params['state'][0], 'code':'fixture'}), timeout=10) as reply:
                                self.assertEqual(reply.status, 200)
                        output = proc.communicate(timeout=18)[0]
                        self.assertNotIn('/oauth/authorize?', output)
                        self.assertNotIn('test-refresh-', output)
                        self.assertEqual(proc.returncode, 2, output)
                    finally:
                        if proc.poll() is None: proc.kill()
            name = 'Local\\MK8-Nextendo-' + uuid.uuid4().hex
            with mmap.mmap(-1, 600, tagname=name):
                launch(name, True)
                launch(name, False)
                fault = 503
                launch(name, False)
                fault = None
                launch(name, False)
                fault = 400
                launch(name, True)
            self.assertEqual(grants, [('authorization_code',''), ('refresh_token','test-refresh-1'),
                                      ('refresh_token','test-refresh-2'), ('refresh_token','test-refresh-2'),
                                      ('refresh_token','test-refresh-4'), ('authorization_code','')])
            with mmap.mmap(-1, 600, tagname=name):
                launch(name, True)
            self.assertEqual(list(Path(tmp).iterdir()), [])

    def test_per_host_tls_pin_separation(self):
        import sys
        sys.path.insert(0, str(ROOT / 'toolchain'))
        from native import DEFAULT_COMPILER, compiler_env
        from host import DEPS
        from nextendo import prepare as prepare_nextendo
        import shutil
        upstream = ROOT / 'upstream/smm2recomp/recomp/runtime'
        with tempfile.TemporaryDirectory(prefix='mk8-nextendo-pin-') as tmp:
            tmp_path = Path(tmp)
            shutil.copytree(upstream, tmp_path / 'runtime')
            prepare_nextendo(tmp_path / 'runtime')
            harness = tmp_path / 'pin_test.c'
            harness.write_text(r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "runtime/net/netcfg.h"
void rt_log(const char *fmt, ...) { (void)fmt; }
uint64_t plat_now_ns(void) { return 0; }
bool nextendo_signed_in(void) { return true; }
bool nextendo_online_status(int timeout_ms, bool *allow, char *reason, size_t cap) {
    (void)timeout_ms; (void)reason; (void)cap; *allow = true; return true;
}
bool mk8_nextendo_enabled(void) { return true; }
bool game_net_config(const char *k, char *out, size_t cap) {
    if (!strcmp(k, "backend") && cap > 8) { strcpy(out, "nextendo"); return true; }
    return false;
}
void game_net_config_set(const char *k, const char *v) { (void)k; (void)v; }
int main(void) {
    uint8_t game_pin[32], znc_pin[32], other_pin[32];
    _putenv("RECOMP_NEXTENDO_TLS_PIN=770551f13152f3d55370de6c039d3859cff0d39882f27c6c9fc6cfdb327d74b8");
    _putenv("RECOMP_NEXTENDO_ZNC_TLS_PIN=");
    net_config_reload();
    assert(net_tls_pin_for_host("g2b309e01-lp1.s.n.srv.nintendo.net", game_pin));
    assert(net_tls_pin_for_host("api-lp1.znc.srv.nintendo.net", znc_pin));
    assert(memcmp(game_pin, znc_pin, 32) == 0);
    assert(game_pin[0] == 0x77 && game_pin[1] == 0x05);

    _putenv("RECOMP_NEXTENDO_ZNC_TLS_PIN=eb22631902f276218368e59dfac73f656bf8391c356e6c37f079049db40d596f");
    net_config_reload();
    assert(net_tls_pin_for_host("g2b309e01-lp1.s.n.srv.nintendo.net", game_pin));
    assert(net_tls_pin_for_host("api-lp1.znc.srv.nintendo.net", znc_pin));
    assert(net_tls_pin_for_host("other.nintendo.net", other_pin));
    assert(game_pin[0] == 0x77 && game_pin[1] == 0x05);
    assert(znc_pin[0] == 0xeb && znc_pin[1] == 0x22);
    assert(memcmp(game_pin, other_pin, 32) == 0);
    assert(memcmp(game_pin, znc_pin, 32) != 0);

    _putenv("RECOMP_NEXTENDO_ZNC_TLS_PIN=invalid-short-pin");
    net_config_reload();
    assert(net_tls_pin_for_host("api-lp1.znc.srv.nintendo.net", znc_pin));
    assert(memcmp(game_pin, znc_pin, 32) == 0);
    uint32_t race_ip, nat_ip, znc_ip;
    _putenv("MK8_NEXTENDO_COMMUNITY=1");
    _putenv("RECOMP_NEXTENDO_SERVER=192.0.2.1");
    _putenv("RECOMP_NEXTENDO_NAT=192.0.2.2");
    net_config_reload();
    assert(net_resolve("g2b309e01-lp1.s.n.srv.nintendo.net", &race_ip));
    assert(net_resolve("nncs2-lp1.n.n.srv.nintendo.net", &nat_ip));
    assert(net_resolve("api-lp1.znc.srv.nintendo.net", &znc_ip));
    assert(race_ip == nat_ip && race_ip != znc_ip);
    return 0;
}
''', encoding='utf-8')
            exe = tmp_path / 'pin_test.exe'
            subprocess.check_call([
                str(DEFAULT_COMPILER), 'cc', '-target', 'x86_64-windows-gnu', '-std=gnu11', '-O1', '-UNDEBUG',
                '-I' + str(DEPS / 'include'), '-L' + str(DEPS / 'lib'),
                str(harness), str(tmp_path / 'runtime/net/netcfg.c'),
                '-lwinpthread', '-lws2_32', '-o', str(exe)
            ], env=compiler_env())
            subprocess.check_call([str(exe)], env=compiler_env())


if __name__ == '__main__': unittest.main()
