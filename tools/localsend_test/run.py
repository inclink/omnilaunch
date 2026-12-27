import glob, hashlib, os, pty, re, select, subprocess, sys, threading, time, base64
cli, out = sys.argv[1], sys.argv[2]
bad = 0
def check(ok, what):
    global bad
    print(("ok  " if ok else "!!  ") + what); bad += not ok
class Phone:  # the real LocalSend, answering every request with `key`
    def __init__(self, name, port, key):
        self.dir = f"{out}/{name}"; self.got = self.dir + "/got"; os.makedirs(self.got)
        env = dict(os.environ, XDG_CONFIG_HOME=self.dir, HOME=self.dir, TERM="xterm", LOCALSEND_ALIAS=name, LOCALSEND_PORT=str(port), LOCALSEND_DESTINATION=self.got)
        self.pid, self.fd = pty.fork()
        if self.pid == 0: os.execve(cli, [cli], env)
        self.text = ""; self.key = key; threading.Thread(target=self.watch, daemon=True).start(); time.sleep(2.5)
    def watch(self):
        seen = 0
        while True:
            try: self.text += os.read(self.fd, 65536).decode("utf8", "ignore")
            except OSError: return
            n = len(re.findall(r"Accept|accept", self.text[seen:]))
            if n and self.key and "wants to" in self.text[seen:] or n and self.key:
                time.sleep(.3); os.write(self.fd, self.key.encode()); seen = len(self.text)
    def fingerprint(self):
        for f in glob.glob(self.dir + "/**/*", recursive=True):
            if os.path.isfile(f):
                m = re.search(r"-----BEGIN CERTIFICATE-----(.*?)-----END", open(f, errors="ignore").read().replace("\\n", "\n"), re.S)
                if m: return hashlib.sha256(base64.b64decode(re.sub(r"\s", "", m[1]))).hexdigest().upper()
def send(*a):
    r = subprocess.run([out + "/send", *map(str, a)], capture_output=True, text=True); print(r.stdout.rstrip()); sys.stdout.write(r.stderr[-3000:]); return r.stdout.split("=> ")[-1]
one, big = out + "/reporte prueba.zip", out + "/video.mp4"; open(one, "wb").write(os.urandom(300001)); open(big, "wb").write(os.urandom(60_000_000))
p = Phone("yes", 53417, "y"); fp = p.fingerprint(); print("phone", fp)
r = send("127.0.0.1", 53417, "https", fp, 0, one, big); check(r.startswith("Done"), "two files, over TLS with its certificate"); time.sleep(.5)
for f in (one, big): check(any(os.path.exists(g) and open(g, "rb").read() == open(f, "rb").read() for g in glob.glob(p.got + "/**/*", recursive=True) if os.path.isfile(g)), "arrived whole: " + os.path.basename(f))
i1 = open(out + "/id.pem").read(); r = send("127.0.0.1", 53417, "https", fp.lower(), 0, one); check(r.startswith("Done") and open(out + "/id.pem").read() == i1, "again, the same identity")
check(send("127.0.0.1", 53417, "https", "00" * 32, 0, one).startswith("Untrusted"), "not the one on the list: nothing sent")
check(send("127.0.0.1", 53999, "https", fp, 0, one).startswith("Failed"), "nobody there")
q = Phone("no", 53418, "n"); check(send("127.0.0.1", 53418, "https", q.fingerprint(), 0, one).startswith("Declined"), "declined")
w = Phone("wait", 53419, ""); check(send("127.0.0.1", 53419, "https", w.fingerprint(), 1500, one).startswith("Cancelled"), "stopped while it waits")
if bad: print(p.text[-1500:], q.text[-800:])
for x in (p, q, w): os.kill(x.pid, 9)
print("%d wrong" % bad if bad else "all good"); sys.exit(bad > 0)
