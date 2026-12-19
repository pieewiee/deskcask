"""Integration test for the Wine build, with no external service or Office profile access."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import subprocess
import threading

ROOT = Path(__file__).resolve().parents[1]


class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def do_GET(self):
        self.server.requests += 1
        self.send_response(200)
        self.send_header('X-Test', 'x' * 1800)
        if self.server.requests % 2:
            self.send_header('Content-Length', '4')
            body = b'ABCD'
        else:
            self.send_header('Transfer-Encoding', 'chunked')
            body = b'2\r\nAB\r\n2\r\nCD\r\n0\r\n\r\n'
        self.end_headers()
        self.wfile.write(body)


if __name__ == '__main__':
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        server.requests = 0
        threading.Thread(target=server.serve_forever, daemon=True).start()
        result = subprocess.run([ROOT/'ms365', 'exec', ROOT/'tools/outlook-http-test.exe',
                                 str(server.server_port)], cwd=ROOT, timeout=60, capture_output=True)
        for line in result.stdout.splitlines():
            if line.startswith(b'test:'):
                print(line.decode())
        if result.returncode or server.requests != 24 or b'test: 24 loopback' not in result.stdout:
            raise SystemExit(f'Loopback test failed after {server.requests} requests')
