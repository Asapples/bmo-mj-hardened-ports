"""Keep Winsock's ICMP reports out of the game's UDP sockets (#252, #271, #303: error 2618-0006)."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT/'runtime/mk8/services/udp_icmp_reset.inc'


def replace(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'UDP ICMP reset boundary changed: {old[:80]}')
    return text.replace(old, new)


def prepare(runtime):
    path = runtime/'services/bsd_host.c'
    text = path.read_text(encoding='utf-8')
    if 'mk8_udp_ignore_icmp' in text:
        return
    marker = 'static void do_recv(BsdSock *s, int fd, IpcReq *req, IpcResp *resp) {'
    text = replace(text, marker, SOURCE.read_text(encoding='utf-8') + '\n' + marker)
    text = replace(text, '''    hsock_nonblock(h);
    BsdSock *s = calloc(1, sizeof *s);''', '''    hsock_nonblock(h);
    if (type == 2) mk8_udp_ignore_icmp(h);
    BsdSock *s = calloc(1, sizeof *s);''')
    text = replace(text, '''        int e = hsock_errno();
        if (!hsock_would_block(e) || nb) {
            if (got) { result_len(resp, (int32_t)got, 0, 0); return; }''', '''        int e = hsock_errno();
        if (s->type == 2 && mk8_udp_icmp_error(e)) {
            // (an ICMP report for an earlier datagram: no data was lost, read the next one). The first ones are
            // logged without LARECOMP_TRACE_BSD, so a report ZIP shows whether a mid-race drop met them (#141, #146).
            static _Atomic unsigned mk8_icmp_dropped;
            unsigned dropped = atomic_fetch_add(&mk8_icmp_dropped, 1) + 1;
            if (bsd_trace() || dropped <= 8 || (dropped & (dropped - 1)) == 0)
                LOG("[bsd] recv %d: ICMP report %d dropped (%u so far)\\n", fd, e, dropped);
            continue;
        }
        if (!hsock_would_block(e) || nb) {
            if (got) { result_len(resp, (int32_t)got, 0, 0); return; }''')
    path.write_text(text, encoding='utf-8')
