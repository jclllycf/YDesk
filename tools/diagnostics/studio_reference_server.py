"""Local, offline Studio GLSL comparison harness. No production YDesk state is used.
Run with Python -I; source contains the upstream shader snapshot (read as data).
The browser compiles those shaders; it never executes downloaded JS/TS.
"""
import argparse
import base64
import json
import re
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('--source', required=True, type=Path)
parser.add_argument('--output', required=True, type=Path)
parser.add_argument('--port', type=int, default=8143)
args = parser.parse_args()
source = args.source.resolve()
output = args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
assets = Path(__file__).resolve().parent / 'studio-reference'

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        route = self.path.split('?', 1)[0]
        root = source if route.startswith('/source/') else assets
        rel = route[len('/source/'):] if route.startswith('/source/') else route.lstrip('/') or 'index.html'
        path = (root / rel).resolve()
        if not path.is_relative_to(root) or not path.is_file() or path.suffix not in ('.html', '.js', '.glsl'):
            self.send_error(404)
            return
        data = path.read_bytes()
        self.send_response(200)
        self.send_header('Content-Type', {'.html':'text/html; charset=utf-8', '.js':'text/javascript; charset=utf-8'}.get(path.suffix, 'text/plain; charset=utf-8'))
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        if self.path != '/capture' or self.headers.get('Origin') not in (f'http://localhost:{args.port}', f'http://127.0.0.1:{args.port}'):
            self.send_error(403)
            return
        length = int(self.headers.get('Content-Length', 0))
        if not 0 < length < 32 * 1024 * 1024:
            self.send_error(413)
            return
        data = json.loads(self.rfile.read(length))
        name = data['name']
        if not re.fullmatch(r'[a-z0-9-]+', name):
            self.send_error(400)
            return
        folder = output / name
        folder.mkdir(exist_ok=True)
        for key in ('background', 'reference'):
            blob = base64.b64decode(data[key].split(',', 1)[1], validate=True)
            if not blob.startswith(b'\x89PNG\r\n\x1a\n'):
                self.send_error(400)
                return
            (folder / (key + '.png')).write_bytes(blob)
        (folder / 'case.json').write_text(json.dumps(data['case'], indent=2), encoding='utf-8')
        self.send_response(200)
        self.end_headers()
        self.wfile.write(b'ok')

print(f'Studio reference harness at http://127.0.0.1:{args.port}', flush=True)
HTTPServer(('127.0.0.1', args.port), Handler).serve_forever()
