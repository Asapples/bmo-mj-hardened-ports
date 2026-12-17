"""Winsock ICMP reports on UDP sockets stay out of the game's matchmaking socket (#252, #271, #303)."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT/'toolchain'))
from native import DEFAULT_COMPILER
from udp_icmp_reset import prepare

UPSTREAM = ROOT/'upstream/smm2recomp/recomp/runtime'

PROBE = r'''
#include <stdio.h>
#include "net/hostsock.h"
#include "udp_icmp_reset.inc"

// Send to a closed loopback port and read back: Windows answers with ICMP "port unreachable".
static int probe(bool fixed) {
    hsock_t a = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP), b = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    hsock_nonblock(a);
    if (fixed) mk8_udp_ignore_icmp(a);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    bind(a, (struct sockaddr *)&addr, sizeof addr);
    bind(b, (struct sockaddr *)&addr, sizeof addr);
    int len = sizeof addr;
    getsockname(b, (struct sockaddr *)&addr, &len);
    hsock_close(b);
    sendto(a, "probe", 5, 0, (struct sockaddr *)&addr, sizeof addr);
    Sleep(200);
    char buf[16];
    int n = recvfrom(a, buf, sizeof buf, 0, NULL, NULL);
    int e = n < 0 ? hsock_errno() : 0;
    hsock_close(a);
    return e;
}

int main(void) {
    hsock_startup();
    int before = probe(false), after = probe(true);
    printf("%d %d %d %d\n", before, after, mk8_udp_icmp_error(WSAENETRESET), mk8_udp_icmp_error(WSAEWOULDBLOCK));
    return 0;
}
'''


class UdpIcmpResetTest(unittest.TestCase):
    def test_prepare_patches_socket_creation_and_receive(self):
        with tempfile.TemporaryDirectory() as tmp:
            runtime = Path(tmp)/'runtime'
            (runtime/'services').mkdir(parents=True)
            source = (UPSTREAM/'services/bsd_host.c').read_text(encoding='utf-8')
            (runtime/'services/bsd_host.c').write_text(source, encoding='utf-8')
            prepare(runtime)
            text = (runtime/'services/bsd_host.c').read_text(encoding='utf-8')
            self.assertIn('if (type == 2) mk8_udp_ignore_icmp(h);', text)
            self.assertIn('if (s->type == 2 && mk8_udp_icmp_error(e)) {', text)
            # the first drops reach game.log without the bsd trace, so report ZIPs show them (#141, #146)
            self.assertIn('if (bsd_trace() || dropped <= 8 || (dropped & (dropped - 1)) == 0)', text)
            self.assertIn('#include <stdatomic.h>', text)
            self.assertLess(text.index('static void mk8_udp_ignore_icmp'), text.index('static void do_socket('))
            prepare(runtime)  # (idempotent)
            self.assertEqual(text, (runtime/'services/bsd_host.c').read_text(encoding='utf-8'))

    def test_host_chain_applies_it(self):
        self.assertIn('prepare_udp_icmp_reset(runtime)', (ROOT/'toolchain/host.py').read_text(encoding='utf-8'))

    @unittest.skipUnless(os.name == 'nt' and DEFAULT_COMPILER.is_file(), 'Windows and the native compiler required')
    def test_winsock_icmp_report_is_suppressed(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            (out/'probe.c').write_text(PROBE, encoding='utf-8')
            exe = out/'probe.exe'
            subprocess.run([str(DEFAULT_COMPILER), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-std=gnu11',
                            '-I', str(UPSTREAM), '-I', str(ROOT/'runtime/mk8/services'), str(out/'probe.c'),
                            '-lws2_32', '-o', str(exe)], check=True, capture_output=True)
            before, after, netreset, wouldblock = map(int, subprocess.run(
                [str(exe)], check=True, capture_output=True, text=True).stdout.split())
        self.assertEqual(before, 10054)  # WSAECONNRESET: what the game used to receive
        self.assertEqual(after, 10035)   # WSAEWOULDBLOCK: no datagram, no error
        self.assertEqual((netreset, wouldblock), (1, 0))


if __name__ == '__main__':
    unittest.main()
