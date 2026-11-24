"""Serves the comparison page: the firmware's BMP next to the page's own drawing.

    py -3 serve.py [port]

It is a development tool, not part of the robot: it serves the face module of the page,
the expression table dumped by host_face, and the BMPs of the expressions.
"""

import os
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))          # vocat-eyes-amoled/
FACE_JS = os.path.join(ROOT, "src", "web", "assets", "face", "face.js")

MIME = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript; charset=utf-8",
    ".json": "application/json",
    ".bmp": "image/bmp",
}


class H(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def _send(self, code, body, ctype):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = urlparse(self.path).path
        if path == "/" or path == "/compare.html":
            return self._file(os.path.join(HERE, "compare.html"), "text/html; charset=utf-8")
        if path == "/face/face.js":
            return self._file(FACE_JS, "text/javascript; charset=utf-8")
        if path == "/exprs.json":
            return self._file(os.path.join(HERE, "exprs.json"), "application/json")
        if path.startswith("/face-") and path.endswith(".bmp"):
            return self._file(os.path.join(HERE, path[1:]), "image/bmp")
        return self._send(404, "not found: " + path, "text/plain; charset=utf-8")

    def _file(self, full, ctype):
        if not os.path.isfile(full):
            return self._send(404, "not found: " + os.path.basename(full), "text/plain; charset=utf-8")
        with open(full, "rb") as f:
            return self._send(200, f.read(), ctype)


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8124
    print("confronto su http://127.0.0.1:%d/?expr=Happy" % port)
    ThreadingHTTPServer(("127.0.0.1", port), H).serve_forever()