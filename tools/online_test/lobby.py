# A stand-in for lobby.libretro.com and its relay, only on this PC, with the
# protocol of RetroArch's netplay (netplay_private.h: RATS, RATL, RATA).
import base64, json, os, socket, struct, sys, threading, urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
RELAY = 55436
rooms, sessions, waiting = {}, {}, {}

class Lobby(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def say(self, text):
        b = text.encode()
        self.send_response(200); self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        if self.path.startswith('/tunnel'): self.say(f'tunnel_addr=127.0.0.1\ntunnel_port={RELAY}\n')
        else: self.say(json.dumps([{'id': i, 'fields': f} for i, f in rooms.items()]))
    def do_POST(self):
        q = dict(urllib.parse.parse_qsl(self.rfile.read(int(self.headers['Content-Length'])).decode(), keep_blank_values=True))
        relay = q['force_mitm'] == '1'
        rooms[1] = dict(username=q['username'], core_name=q['core_name'], core_version=q['core_version'], game_name=q['game_name'],
            game_crc=q['game_crc'], ip='127.0.0.1', port=int(q['port']), host_method=3 if relay else 1, mitm_ip='127.0.0.1' if relay else '',
            mitm_port=RELAY if relay else 0, mitm_session=q['mitm_session'], has_password=q['has_password'] == '1',
            has_spectate_password=False, connectable=True, is_retroarch=True, player_count=int(q.get('player_count', 0)))
        self.say('status=OK\nid=1\nusername=%s\nconnectable=true\n' % q['username'])

def full(s, n):
    b = b''
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return b
def pump(a, b):
    try:
        while (d := a.recv(65536)): b.sendall(d)
    except OSError: pass
    for s in (a, b):
        try: s.shutdown(socket.SHUT_RDWR)
        except OSError: pass
def one(s):
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    b = full(s, 16); magic, who = b[:4], b[4:]
    if magic == b'RATS' and who == bytes(12):
        who = os.urandom(12); sessions[who] = s; s.sendall(b'RATS' + who)
        try:
            while True:
                r = full(s, 16)
                if r[:4] == b'RATA': s.sendall(r + bytes(10) + b'\xff\xff' + bytes([127, 0, 0, 1]))
        except (EOFError, OSError): sessions.pop(who, None)
    elif magic == b'RATS' and who in sessions:
        link = os.urandom(12); waiting[link] = s; sessions[who].sendall(b'RATL' + link)
    elif magic == b'RATL' and who in waiting:
        c = waiting.pop(who); print('relay: joined', flush=True)
        threading.Thread(target=pump, args=(c, s), daemon=True).start(); pump(s, c)
    else: print('relay: refused', magic, flush=True); s.close()
def relay():
    l = socket.create_server(('127.0.0.1', RELAY))
    while True: threading.Thread(target=one, args=(l.accept()[0],), daemon=True).start()
threading.Thread(target=relay, daemon=True).start()
ThreadingHTTPServer(('127.0.0.1', 80), Lobby).serve_forever()
