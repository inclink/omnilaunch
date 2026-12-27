#!/usr/bin/env python3
"""What the Roku channel shows with the game paused, the console at HOME (SIGSTOP)
and the game closed, in the simulator, with its pictures.
  python3 roku_away.py <the tv program> <channel.zip> <folder for the pictures>"""
import subprocess, sys, time, threading, os, signal, pty, shutil
prog, channel, out = sys.argv[1:4]; os.makedirs(out, exist_ok=True); out = os.path.abspath(out)
said = []; bad = []
def start(t, **e):
    p = subprocess.Popen(['stdbuf', '-oL', prog, str(t), 'move'], stdout=subprocess.PIPE, text=True, env={**os.environ, **e})
    threading.Thread(target=lambda: [said.append(l.strip()) for l in p.stdout], daemon=True).start(); return p
def ok(name, good, more=''):
    print(('ok     ' if good else 'FAILED ') + name, more, flush=True)
    if not good: bad.append(name)
p = start(100, PAUSE='14,18')
pid, fd = pty.fork()
if pid == 0:
    os.chdir(out); os.execvp('brs-cli', ['brs-cli', '-a', '40', '-s', 'now.png', os.path.abspath(channel)])
text = bytearray()
def read():
    try:
        while True: text.extend(os.read(fd, 65536))
    except OSError: pass
threading.Thread(target=read, daemon=True).start()
def picture(name):
    os.write(fd, b'\x13'); time.sleep(1)
    new = [f for f in os.listdir(out) if f.startswith('now')]
    if new: shutil.move(os.path.join(out, sorted(new)[-1]), os.path.join(out, name + '.png'))
    ok('a picture of ' + name, bool(new))
while not any('connected' in x for x in said) and p.poll() is None: time.sleep(.1)
began = time.time(); time.sleep(6); picture('playing')
while not any('PAUSED' in x for x in said) and time.time() - began < 20: time.sleep(.05)
time.sleep(1.5); picture('pause'); time.sleep(4); n = len(said)
os.kill(p.pid, signal.SIGSTOP); time.sleep(4); picture('home'); time.sleep(5); os.kill(p.pid, signal.SIGCONT); time.sleep(5)
ok('back from HOME on the same connection', not any('connected' in x or 'silent' in x for x in said[n:]), [x for x in said[n:] if 'away' in x]); picture('back')
os.kill(p.pid, signal.SIGSTOP); time.sleep(3); p.kill(); time.sleep(1.5); picture('closed'); time.sleep(6); picture('looking')
n = len(said); p = start(14); time.sleep(8); ok('it finds the next game', any('connected' in x for x in said[n:])); picture('again')
p.wait(); os.kill(pid, signal.SIGKILL)
t = bytes(text).decode('utf8', 'ignore'); wrong = [l for l in t.splitlines() if 'untime' in l or 'rror' in l]
ok('no errors in the channel', not wrong, wrong[:3])
print('roku_away: FAILED' if bad else 'roku_away: OK'); sys.exit(bool(bad))
