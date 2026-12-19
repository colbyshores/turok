#!/usr/bin/env python3
"""server.py -- a local stand-in for archive.org (and the GitHub fallback) for tools/test_updater_host.sh.

    server.py <port> <cert.pem> <key.pem> <state dir> <fixture.json> <payload.cia>

HTTPS on 127.0.0.1 only. What it answers is read from <state dir>/mode.json at every request, so one server
serves every scenario:
    version     the item's metadata.version
    meta_delay  seconds to stall before the metadata answer (a check the player walks away from)
    dl          ok | slow | short | 404     how turok.cia is served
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
import http.server
import json
import os
import ssl
import sys
import time


def main(argv):
    port, cert, key, state, fixture, payload_path = argv
    port = int(port)
    with open(fixture) as f:
        base = json.load(f)
    with open(payload_path, 'rb') as f:
        payload = f.read()
    sha1 = hashlib.sha1(payload).hexdigest()

    def mode():
        try:
            with open(os.path.join(state, 'mode.json')) as f:
                return json.load(f)
        except (OSError, ValueError):
            return {}

    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def log_message(self, fmt, *args):
            with open(os.path.join(state, 'requests.log'), 'a') as f:
                f.write(self.path + '\n')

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
                        e['size'] = str(len(payload))
                        e['mtime'] = str(m.get('mtime', 1797700000))
                        e['sha1'] = sha1
                self.send_body(200, json.dumps(d).encode(), 'application/json')
                return
            if self.path in ('/32/items/turok3ds-port/turok.cia', '/download/turok3ds-port/turok.cia'):
                dl = m.get('dl', 'ok')
                if dl == '404':
                    self.send_body(404, b'not found', 'text/plain')
                    return
                self.send_response(200)
                self.send_header('Content-Type', 'application/octet-stream')
                self.send_header('Content-Length', str(len(payload)))
                self.end_headers()
                if dl == 'short':
                    self.wfile.write(payload[:len(payload) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
                step = 32 * 1024
                for i in range(0, len(payload), step):
                    try:
                        self.wfile.write(payload[i:i + step])
                        self.wfile.flush()
                    except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                        return
                    if dl == 'slow':
                        time.sleep(0.25)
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
