"""Serve only the local client directory, on loopback."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


class Handler(SimpleHTTPRequestHandler):
    extensions_map = {**SimpleHTTPRequestHandler.extensions_map, ".mjs": "text/javascript"}

    def end_headers(self):
        self.send_header("Content-Security-Policy",
                         "default-src 'self'; connect-src 'self'; object-src 'none'; frame-ancestors 'none'")
        self.send_header("X-Content-Type-Options", "nosniff")
        super().end_headers()

    def list_directory(self, path):
        self.send_error(404)
        return None


if __name__ == "__main__":
    handler = partial(Handler, directory=Path(__file__).resolve().parent)
    with ThreadingHTTPServer(("127.0.0.1", 8765), handler) as server:
        print("T-Display PC klient: http://127.0.0.1:8765/", flush=True)
        server.serve_forever()
