"""
Simple, zero-dependency HTTP server to host the React E1 & E2 Systems Dashboard
for presentation and demonstration to Dr. Sujata C.
Runs on Python 3.x using standard library only.
"""

import http.server
import socketserver
import os
import sys
import webbrowser

PORT = 8000
BASE_DIR = os.path.dirname(os.path.abspath(__file__))
DIST_DIR = os.path.join(BASE_DIR, "dist")
SERVE_DIR = DIST_DIR if os.path.exists(DIST_DIR) else BASE_DIR

class CustomHandler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=SERVE_DIR, **kwargs)

    def end_headers(self):
        self.send_header('Access-Control-Allow-Origin', '*')
        self.send_header('Cache-Control', 'no-store, no-cache, must-revalidate')
        super().end_headers()

def main():
    os.chdir(SERVE_DIR)
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("", PORT), CustomHandler) as httpd:
        url = f"http://localhost:{PORT}/"
        print("=" * 70)
        print("  LOG SEARCH SYSTEM — REACT E1 & E2 ENGINE DASHBOARD")
        print("=" * 70)
        print(f"  [+] Serving React build from: {SERVE_DIR}")
        print(f"  [+] Dashboard live at: {url}")
        print("  [+] Ready for demonstration to Dr. Sujata C")
        print("  [+] Press Ctrl+C to stop the server")
        print("=" * 70)

        try:
            webbrowser.open(url)
        except Exception:
            pass

        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nShutting down server. Demo complete.")
            httpd.server_close()
            sys.exit(0)

if __name__ == '__main__':
    main()
