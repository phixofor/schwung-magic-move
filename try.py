#!/usr/bin/env python3
"""Try the phone page without a Move: ./try.py ADDRESS [PORT]

Serves magic-move/page.html over HTTPS with a certificate of our own, as the module will on Move.
Browsers only give motion to pages that came over HTTPS. The page posts plain requests,
because Safari refuses WebSockets with such a certificate even after the warning."""
import http.server, pathlib, ssl, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).parent
seen = {'n': 0, 'at': 0.0}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'                    # one connection for all the posts
    timeout = 60

    def answer(self, code, body=b''):
        self.send_response(code)
        if body:
            self.send_header('Content-Type', 'text/html; charset=utf-8')
        self.send_header('Cache-Control', 'no-store')
        if code != 204:
            self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == '/':
            self.answer(200, (HERE / 'magic-move' / 'page.html').read_bytes())
        else:
            self.answer(404)

    def do_POST(self):
        size = int(self.headers.get('Content-Length') or 0)
        if self.path != '/m' or not 0 < size <= 1024:
            self.close_connection = True             # the body was not read
            return self.answer(400)
        text = self.rfile.read(size).decode('utf-8', 'replace')
        self.answer(204)
        seen['n'] += 1
        if text.startswith('about ') or time.time() - seen['at'] >= 1:
            print(time.strftime('%H:%M:%S'), repr(text), seen['n'], 'posts', flush=True)
            seen.update(n=0, at=time.time())

    def log_message(self, *a):
        pass


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def finish_request(self, sock, addr):            # shake hands here, in the thread of this phone
        sock.settimeout(10)
        with self.tls.wrap_socket(sock, server_side=True) as s:
            super().finish_request(s, addr)

    def handle_error(self, sock, addr):
        print(time.strftime('%H:%M:%S'), addr[0], repr(sys.exc_info()[1])[:120], flush=True)


def main():
    host, port = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 7443
    with tempfile.TemporaryDirectory() as d:
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'ec', '-pkeyopt', 'ec_paramgen_curve:P-256', '-nodes', '-days', '800',
                        '-subj', '/CN=Magic Move', '-addext', f'subjectAltName=IP:{host}', '-addext', 'extendedKeyUsage=serverAuth',
                        '-keyout', f'{d}/k', '-out', f'{d}/c'], check=True, capture_output=True)
        server = Server((host, port), Handler)
        server.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        server.tls.load_cert_chain(f'{d}/c', f'{d}/k')
    print(f'https://{host}:{port}', flush=True)
    server.serve_forever()


if __name__ == '__main__':
    main()
