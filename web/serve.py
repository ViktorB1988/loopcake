# Static file server for the web pages: like `python -m http.server`, but tells the browser never to cache (so edits always show up).
import functools, http.server, os, sys
class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header('Cache-Control', 'no-store')
        super().end_headers()
root = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
port = int(sys.argv[1]) if len(sys.argv) > 1 else 8777
http.server.ThreadingHTTPServer(('', port), functools.partial(Handler, directory=root)).serve_forever()
