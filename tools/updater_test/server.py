#!/usr/bin/env python3
"""server.py -- a local stand-in for archive.org (and the GitHub fallback) for tools/test_updater_host.sh.

    server.py <port> <cert.pem> <key.pem> <state dir> <fixture.json> <payload.cia>

HTTPS on 127.0.0.1 only. What it answers is read from <state dir>/mode.json at every request, so one server
serves every scenario:
    version     the item's metadata.version
    meta_delay  seconds to stall before the metadata answer (a check the player walks away from)
    size        optional override of turok.cia's reported size in the metadata (pair with dl=partial64)
    dl          ok | slow | short | 404 | no_range | wrong_range | overlong | one_range_500 | redirect
                | cr_bad | cr_foo | cr_foo_ok | cr_trail | cr_big | partial64
                | odd | drop_once | refuse_one | bad_crc
                    how turok.cia is served (range-aware unless noted):
                     no_range ignores Range and answers 200 with the whole file
                     wrong_range answers 206 but the Content-Range span is shifted by one byte
                     cr_bad 206 with a truncated Content-Range (no /total); cr_foo answers 206 with a
                     decoy header NAMED Content-Range-Foo and no real Content-Range; cr_foo_ok answers
                     206 with the decoy header AND a valid Content-Range (the decoy must be ignored,
                     not treated as a malformed one); cr_trail appends
                     garbage after the total; cr_big pads the line past any sane parser buffer
                     partial64 truncates the served file to an exact multiple of 64 KiB (pair with
                     size), answers Range requests with a valid Content-Range but closes the
                     connection after HALF the promised span (every part dies PARTIAL_FILE), and
                     answers plain GETs close-delimited (no Content-Length) with the whole truncated
                     file (the same-route fallback)
                     odd sends 1000 body bytes ahead of the rest, so chunks do not line up with the buffers;
                     drop_once closes the second range's connection after half its body, once per mode file;
                     refuse_one answers the last range's first request 503, once per mode file;
                     bad_crc publishes a crc32 the served bytes do not have
    dl_sleep    seconds to sleep after each 32 KiB body chunk (slow progress sampling)
                     overlong answers 206 with the right Content-Range but streams the WHOLE file
                     one_range_500 answers any Range request with 500, plain GETs normally
                     redirect 30x's the primary route to the same file with ?moved=1, which is
                     range-aware; redir_code (default 302) picks 301/302/307
                    (Range requests get 206 + Content-Range, like archive.org;
                     no_range ignores Range and answers 200 with the whole file)
Routes (the paths the real hosts use, so updater.cfg only changes the host):
    /metadata/turok3ds-port                 the captured turok3ds-port response with this server (the request's
                                            Host) as d1 and its own dir,
                                            turok.cia's size/mtime/sha1 set to the payload's
    /32/items/turok3ds-port/turok.cia       the direct item-server URL the library builds from d1 + dir
    /download/turok3ds-port/turok.cia       the configured fallback route
    anything else (the GitHub API)          404
Every request is appended to <state dir>/requests.log.
"""
import hashlib
import threading
import http.server
import json
import os
import ssl
import sys
import time
import zlib


def parse_range(hdr, total):
    """Single byte range -> (start, end) inclusive, None if absent/unsupportable,
    'invalid' if unsatisfiable. Matches what the updater library sends."""
    if not hdr or not hdr.startswith('bytes='):
        return None
    spec = hdr[6:].split(',')[0].strip()
    s, _, e = spec.partition('-')
    try:
        if s == '':
            n = int(e)
            if n == 0:
                return 'invalid'
            return (max(0, total - n), total - 1)
        start = int(s)
        end = int(e) if e else total - 1
    except ValueError:
        return None
    if start >= total or end < start:
        return 'invalid'
    return (start, min(end, total - 1))


def main(argv):
    port, cert, key, state, fixture, payload_path = argv
    port = int(port)
    with open(fixture) as f:
        base = json.load(f)
    with open(payload_path, 'rb') as f:
        payload = f.read()
    dropped = set()
    sent_lock = threading.Lock()
    sha1 = hashlib.sha1(payload).hexdigest()

    def mode():
        try:
            with open(os.path.join(state, 'mode.json')) as f:
                return json.load(f)
        except (OSError, ValueError):
            return {}

    def mode_id():
        return os.stat(os.path.join(state, 'mode.json')).st_mtime_ns

    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def log_message(self, fmt, *args):
            rng = self.headers.get('Range') or '-'
            with open(os.path.join(state, 'requests.log'), 'a') as f:
                f.write(self.path + ' range=' + rng + '\n')

        def send_body(self, code, body, ctype):
            self.send_response(code)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            m = mode()
            if self.path == '/metadata/turok3ds-port':
                time.sleep(float(m.get('meta_delay', 0)))
                d = json.loads(json.dumps(base))
                d['metadata']['version'] = m.get('version', '2.1.0')
                d['d1'] = self.headers.get('Host') or f'127.0.0.1:{port}'   # this server, as the client named it
                d['dir'] = '/32/items/turok3ds-port'
                for e in d['files']:
                    if e['name'] == 'turok.cia':
                        e['size'] = str(m.get('size', len(payload)))
                        e['mtime'] = str(m.get('mtime', 1797700000))
                        e['sha1'] = sha1
                        crc = zlib.crc32(payload[:m.get('size', len(payload))]) ^ (m.get('dl') == 'bad_crc')
                        e['crc32'] = f'{crc:08x}'
                self.send_body(200, json.dumps(d).encode(), 'application/json')
                return
            if self.path in ('/32/items/turok3ds-port/turok.cia', '/download/turok3ds-port/turok.cia') \
                    or self.path.startswith('/32/items/turok3ds-port/turok.cia?'):
                # the '?'-suffixed path is the redirect target: served range-aware, and it must NOT
                # re-trigger the redirect (that is the no-'?' primary path only)
                dl = m.get('dl', 'ok')
                ds = float(m.get('dl_sleep', 0))   # seconds to sleep after each 32 KiB body chunk
                pl = payload
                if dl == 'partial64':
                    pl = payload[:len(payload) // 65536 * 65536]   # exact multiple of 64 KiB
                if dl == 'redirect' and self.path.startswith('/32/items/') and '?' not in self.path:
                    self.send_response(int(m.get('redir_code', 302)))
                    self.send_header('Location', '/32/items/turok3ds-port/turok.cia?moved=1')
                    self.send_header('Content-Length', '0')
                    self.end_headers()
                    return
                if dl == 'one_range_500' and self.headers.get('Range'):
                    self.send_body(500, b'range not available today', 'text/plain')
                    return
                if dl == '404':
                    self.send_body(404, b'not found', 'text/plain')
                    return
                rng = parse_range(self.headers.get('Range'), len(pl))
                if rng == 'invalid':
                    self.send_response(416)
                    self.send_header('Content-Range', f'bytes */{len(pl)}')
                    self.send_header('Content-Length', '0')
                    self.end_headers()
                    return
                if rng and dl != 'no_range':
                    s0, e0 = rng
                    if dl == 'refuse_one' and e0 == len(pl) - 1 and mode_id() not in dropped:
                        dropped.add(mode_id())
                        self.send_body(503, b'busy', 'text/plain')
                        return
                    self.send_response(206)
                    self.send_header('Content-Type', 'application/octet-stream')
                    # the strict client-side validation must refuse every one of these BEFORE any
                    # body byte is trusted: shifted span, missing total, decoy header name, trailing
                    # garbage, oversized line
                    cr = f'bytes {s0}-{e0}/{len(pl)}'
                    if dl == 'wrong_range':
                        cr = f'bytes {s0 + 1}-{e0 + 1}/{len(pl)}'
                    elif dl == 'cr_bad':
                        cr = f'bytes {s0}-{e0}'
                    elif dl == 'cr_trail':
                        cr = f'bytes {s0}-{e0}/{len(pl)} junk'
                    elif dl == 'cr_big':
                        cr = f'bytes {s0}-{e0}/{len(pl)}' + ' ' * 160
                    if dl == 'cr_foo':
                        self.send_header('Content-Range-Foo', f'bytes {s0}-{e0}/{len(pl)}')
                    elif dl == 'cr_foo_ok':
                        self.send_header('Content-Range-Foo', 'not-a-content-range')
                        self.send_header('Content-Range', cr)
                    else:
                        self.send_header('Content-Range', cr)
                    self.send_header('Accept-Ranges', 'bytes')
                    self.send_header('Content-Length',
                                     str(len(pl) if dl == 'overlong' else e0 - s0 + 1))
                    self.end_headers()
                    data = pl[s0:] if dl == 'overlong' else pl[s0:e0 + 1]
                    if dl == 'short':
                        data = data[:len(data) // 2]
                    drop = dl == 'drop_once' and s0 > 0
                    if drop and mode_id() not in dropped:
                        dropped.add(mode_id())
                        data = data[:len(data) // 2]
                        self.close_connection = True
                    if dl == 'partial64':
                        data = data[:max(1, len(data) // 2)]   # every part dies mid-body: PARTIAL_FILE
                    if dl == 'odd' and len(data) > 1000:
                        self.wfile.write(data[:1000])     # nginx puts the headers and the first body bytes in one record
                        self.wfile.flush()
                        time.sleep(0.05)
                        data = data[1000:]
                    step = 32 * 1024
                    for i in range(0, len(data), step):
                        try:
                            self.wfile.write(data[i:i + step])
                            self.wfile.flush()
                            with sent_lock, open(os.path.join(state, 'sent.log'), 'a') as f:
                                f.write(f'{len(data[i:i + step])}\n')
                        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                            return
                        if dl == 'slow':
                            time.sleep(0.25)
                        if ds:
                            time.sleep(ds)
                    if dl in ('short', 'partial64'):
                        self.close_connection = True
                    return
                if dl == 'partial64':
                    # close-delimited (no Content-Length): curl stays in perform until the close,
                    # which the sleep after the LAST chunk delays - the exact-multiple final
                    # publish is then observably Downloading, not a sub-millisecond race
                    self.send_response(200)
                    self.send_header('Accept-Ranges', 'bytes')
                    self.send_header('Content-Type', 'application/octet-stream')
                    self.end_headers()
                    step = 32 * 1024
                    for i in range(0, len(pl), step):
                        try:
                            self.wfile.write(pl[i:i + step])
                            self.wfile.flush()
                        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                            return
                        if ds:
                            time.sleep(ds)
                    self.close_connection = True
                    return
                self.send_response(200)
                self.send_header('Accept-Ranges', 'bytes')
                self.send_header('Content-Type', 'application/octet-stream')
                self.send_header('Content-Length', str(len(pl)))
                self.end_headers()
                if dl == 'short':
                    self.wfile.write(pl[:len(pl) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                step = 32 * 1024
                for i in range(0, len(pl), step):
                    try:
                        self.wfile.write(pl[i:i + step])
                        self.wfile.flush()
                    except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                        return
                    if dl == 'slow':
                        time.sleep(0.25)
                    if ds:
                        time.sleep(ds)
                return
            self.send_body(404, b'{"message":"Not Found"}', 'application/json')

    srv = http.server.ThreadingHTTPServer(('127.0.0.1', port), H)
    srv.daemon_threads = True
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    with open(os.path.join(state, f'ready.{port}'), 'w') as f:
        f.write('ok\n')
    srv.serve_forever()


if __name__ == '__main__':
    main(sys.argv[1:])
