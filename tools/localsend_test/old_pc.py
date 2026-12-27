# LocalSend up to 1.17 on a PC answers in chunks (Dart's HttpServer), the newer
# ones with a length. This one answers as the old one does, over TLS and plain,
# with the ways in which such an answer can arrive.
#   python3 tools/localsend_test/old_pc.py <folder with `send`>      (test.sh runs it)
import hashlib, json, os, re, socket, ssl, subprocess, sys, threading, time
out = sys.argv[1]; bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "!!  ") + what); bad += not ok
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", out + "/k.pem", "-out", out + "/c.pem", "-days", "9", "-subj", "/CN=LocalSend User"], check=True, capture_output=True)
fp = hashlib.sha256(ssl.PEM_cert_to_DER_cert(open(out + "/c.pem").read())).hexdigest().upper()
class Pc:
    def __init__(self, tls, pieces, name="transfer-encoding: chunked", fail=0):
        self.pieces, self.name, self.fail, self.got, self.session = pieces, name, fail, {}, None
        self.s = socket.create_server(("127.0.0.1", 0)); self.port = self.s.getsockname()[1]
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER) if tls else None
        if tls: self.ctx.load_cert_chain(out + "/c.pem", out + "/k.pem")
        threading.Thread(target=self.run, daemon=True).start()
    def run(self):
        while True:
            c, _ = self.s.accept()
            try: self.one(self.ctx.wrap_socket(c, server_side=True) if self.ctx else c)
            except OSError as e: print("   pc:", e)
    def answer(self, c, code, body):
        b = json.dumps(body).encode()
        c.sendall((f"HTTP/1.1 {code} X\r\nx-frame-options: SAMEORIGIN\r\ncontent-type: application/json; charset=utf-8\r\nconnection: close\r\n{self.name}\r\n\r\n").encode())
        n = max(1, len(b) // self.pieces + 1)
        for i in range(0, len(b), n): c.sendall(b"%x\r\n" % len(b[i:i + n]) + b[i:i + n] + b"\r\n"); time.sleep(.01)
        c.sendall(b"0\r\n\r\n")
    def one(self, c):
        d = b""
        while b"\r\n\r\n" not in d: d += c.recv(65536)
        head, body = d.split(b"\r\n\r\n", 1); size = int(re.search(rb"(?i)content-length: (\d+)", head)[1]); path = head.split()[1].decode()
        while len(body) < size: body += c.recv(65536)
        if "prepare-upload" in path:
            if self.session: self.answer(c, 409, {"message": "Blocked by another session"})
            else: self.session = "5f0c-1"; self.files = json.loads(body)["files"]; self.answer(c, 200, {"sessionId": self.session, "files": {k: "t" + k for k in self.files}})
        elif "/cancel" in path: self.session = None; self.answer(c, 200, {})
        elif self.fail: self.answer(c, 500, {"message": "no"})
        else:
            i = re.search(r"fileId=(\w+)&token=t\1", path)[1]; self.got[self.files[i]["fileName"]] = body; self.answer(c, 200, {})
            if len(self.got) == len(self.files): self.session = None
        c.close()
def send(pc, tls, *files):
    r = subprocess.run([out + "/send", "127.0.0.1", str(pc.port), "https" if tls else "http", fp if tls else "", "0", *files], capture_output=True, text=True)
    sys.stdout.write(r.stderr[-1500:]); return r.stdout.split("=> ")[-1].strip()
files = [out + "/Captura 1.jpg", out + "/Captura 2.jpg"]
for f in files: open(f, "wb").write(os.urandom(700_003))
for tls in (True, False):
    for pieces, name in ((1, "transfer-encoding: chunked"), (7, "Transfer-Encoding:chunked"), (3, "Transfer-Encoding:  Chunked")):
        pc = Pc(tls, pieces, name); r = send(pc, tls, *files)
        check(r.startswith("Done") and all(pc.got.get(os.path.basename(f)) == open(f, "rb").read() for f in files), f"{'TLS' if tls else 'plain'}, {pieces} piece(s), '{name}': {r}")
pc = Pc(True, 1, fail=1); r = send(pc, True, files[0]); check(r.startswith("Failed") and pc.session is None, "it could not save it: told that it is over, not left busy: " + r)
print("%d wrong" % bad if bad else "all good"); sys.exit(bad > 0)
