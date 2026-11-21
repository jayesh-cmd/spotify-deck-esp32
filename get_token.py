#!/usr/bin/env python3
"""
Spotify Token Helper for Standalone ESP32 Bag Charm
Generates refresh token and formatted C++ defines for src/config.h
"""

import sys
import base64
import urllib.parse
import webbrowser
from http.server import HTTPServer, BaseHTTPRequestHandler
import requests

REDIRECT_URI = "http://127.0.0.1:8888/callback"
PORT = 8888
SCOPES = "user-read-playback-state user-modify-playback-state user-read-currently-playing"

auth_code = None

class OAuthHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        global auth_code
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path == "/callback":
            params = urllib.parse.parse_qs(parsed.query)
            if "code" in params:
                auth_code = params["code"][0]
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.end_headers()
                self.wfile.write(b"<h1>Authorization successful!</h1><p>You can close this tab and return to the terminal.</p>")
            else:
                self.send_response(400)
                self.end_headers()
                self.wfile.write(b"<h1>Authorization failed</h1>")
        else:
            self.send_response(404)
            self.end_headers()

    def log_message(self, format, *args):
        pass  # Suppress default server access logs

def main():
    print("=" * 60)
    print("Spotify Deck - Token Generator for Standalone Bag Charm")
    print("=" * 60)
    print("\nBefore starting, ensure your Spotify Developer App has:")
    print(f"Redirect URI: {REDIRECT_URI}\n")

    client_id = input("Enter Spotify Client ID: ").strip()
    client_secret = input("Enter Spotify Client Secret: ").strip()

    if not client_id or not client_secret:
        print("Error: Client ID and Secret are required.")
        sys.exit(1)

    auth_url = (
        "https://accounts.spotify.com/authorize?"
        + urllib.parse.urlencode({
            "client_id": client_id,
            "response_type": "code",
            "redirect_uri": REDIRECT_URI,
            "scope": SCOPES,
        })
    )

    print("\nOpening browser for Spotify login and authorization...")
    webbrowser.open(auth_url)

    server = HTTPServer(("127.0.0.1", PORT), OAuthHandler)
    print("Waiting for callback on port 8888...")
    while auth_code is None:
        server.handle_request()
    server.server_close()

    print("\nExchanging authorization code for refresh token...")
    auth_header = base64.b64encode(f"{client_id}:{client_secret}".encode()).decode()
    res = requests.post(
        "https://accounts.spotify.com/api/token",
        headers={
            "Authorization": f"Basic {auth_header}",
            "Content-Type": "application/x-www-form-urlencoded",
        },
        data={
            "grant_type": "authorization_code",
            "code": auth_code,
            "redirect_uri": REDIRECT_URI,
        },
        timeout=15,
    )

    if res.status_code != 200:
        print(f"Error exchanging token: HTTP {res.status_code}")
        print(res.text)
        sys.exit(1)

    token_data = res.json()
    refresh_token = token_data.get("refresh_token")

    if not refresh_token:
        print("Error: No refresh token returned. Did you grant permissions?")
        sys.exit(1)

    print("\n" + "=" * 60)
    print("Copy and paste these lines into src/config.h:")
    print("=" * 60 + "\n")
    print(f'#define SPOTIFY_CLIENT_ID     "{client_id}"')
    print(f'#define SPOTIFY_CLIENT_SECRET "{client_secret}"')
    print(f'#define SPOTIFY_REFRESH_TOKEN "{refresh_token}"')
    print(f'#define SPOTIFY_AUTH_BASIC    "{auth_header}"\n')
    print("=" * 60)

if __name__ == "__main__":
    main()
