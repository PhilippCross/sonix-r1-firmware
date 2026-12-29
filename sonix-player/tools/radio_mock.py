#!/usr/bin/env python3
"""Two servers of a radio directory, for tests/graphite_radio.inc.

    python3 tools/radio_mock.py PORT

PORT takes the connection and never says a word; PORT+1 answers with lists of
genres, countries, languages and stations, in pages. Every request is logged.
"""
import http.server
import json
import socket
import sys
import threading
import urllib.parse

port = int(sys.argv[1])


def silent():
    server = socket.create_server(('127.0.0.1', port), backlog=32)
    kept = []
    while True:
        kept.append(server.accept()[0])
        print('silent: a connection', flush=True)


TERMS = {
    '/json/tags': [('pop', 900), ('rock', 800), ('jazz', 700), ('ambient', 60)],
    '/json/countries': [('Germany', 900), ('France', 800), ('Norway', 100)],
    '/json/languages': [('english', 900), ('german', 800), ('polish', 100)],
}


class Lists(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        query = dict(urllib.parse.parse_qsl(url.query))
        if url.path in TERMS:
            answer = [{'name': name, 'iso_3166_1': '', 'stationcount': count} for name, count in TERMS[url.path]]
        elif url.path == '/json/stations/search':
            what = query.get('tag') or query.get('country') or query.get('language') or query.get('name')
            first = int(query.get('offset', 0))
            answer = [{'stationuuid': f'{what}-{i:04d}', 'name': f'{what.capitalize()} {i + 1}', 'url_resolved': f'http://127.0.0.1:9/{i}',
                       'codec': 'MP3', 'bitrate': 128, 'tags': what, 'country': 'Germany'} for i in range(first, min(first + 100, 150))]
        else:
            self.send_error(404)
            return
        body = json.dumps(answer).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, form, *args):
        print('lists:', form % args, flush=True)


threading.Thread(target=silent, daemon=True).start()
http.server.ThreadingHTTPServer(('127.0.0.1', port + 1), Lists).serve_forever()
