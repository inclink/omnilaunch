#!/usr/bin/env python3
"""What the page says when the game is paused, the console goes to HOME (the
program stops: SIGSTOP), comes back, is closed there, or loses its network.
  python3 away.py <the tv program> <folder for the pictures>"""
import subprocess, sys, time, threading, os, signal
from playwright.sync_api import sync_playwright
prog, out = sys.argv[1], sys.argv[2]; os.makedirs(out, exist_ok=True)
said = []; bad = []
def start(t, **e):
    p = subprocess.Popen([prog, str(t), 'move'], stdout=subprocess.PIPE, text=True, env={**os.environ, **e})
    threading.Thread(target=lambda: [said.append(l.strip()) for l in p.stdout], daemon=True).start(); return p
def ok(name, good, more=''):
    print(('ok     ' if good else 'FAILED ') + name, more, flush=True)
    if not good: bad.append(name)
p = start(200, PAUSE='4,7'); time.sleep(.4)
with sync_playwright() as w:
    b = w.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--no-sandbox'])
    g = b.new_context(viewport={'width': 390, 'height': 780}, device_scale_factor=2, has_touch=True, is_mobile=True, locale='es-MX').new_page()
    errors = []; g.on('pageerror', lambda e: errors.append(str(e)))
    now = lambda: g.evaluate("[getComputedStyle(document.getElementById('w')).display=='none'?'':document.getElementById('w').className,document.getElementById('s').className]")
    def until(what, most):
        t = time.time()
        while time.time() - t < most:
            if now()[0] == what: return round(time.time() - t, 2)
            time.sleep(.03)
        return None
    g.goto('http://127.0.0.1:8080/'); ok('it plays', until('', 3) is not None)
    t = until('pause over', 5); ok('the menu opens: it says so', t is not None and 'dim' in now()[1], now()); time.sleep(.8); g.screenshot(path=out + '/pause.png')
    seen = {now()[0] for _ in range(40) if not time.sleep(.02)}; ok('without flicker', seen == {'pause over'}, seen)
    ok('and goes away', until('', 4) is not None and 'dim' not in now()[1])
    for away in (3, 12):
        time.sleep(1); n = len(said); os.kill(p.pid, signal.SIGSTOP); t = until('home over', 3); ok('HOME: seen at', t is not None and t < 2, t); time.sleep(.9)
        if away == 3: g.screenshot(path=out + '/home.png')
        time.sleep(away); ok('it stays', now()[0] == 'home over', now()); os.kill(p.pid, signal.SIGCONT); t = until('', 3); ok('back after', t is not None and t < .6, t); time.sleep(2)
        ok('on the same connection', not any('connected' in x or 'silent' in x for x in said[n:]), [x for x in said[n:] if 'away' in x])
    v = b.new_context(viewport={'width': 1280, 'height': 720}, locale='en-US').new_page(); v.goto('http://127.0.0.1:8080/'); time.sleep(1.5)
    os.kill(p.pid, signal.SIGSTOP); time.sleep(2.5); v.screenshot(path=out + '/home_wide.png'); p.kill(); time.sleep(.6); ok('closed from HOME', now()[0] == 'closed over', now()); time.sleep(.6); g.screenshot(path=out + '/closed.png'); v.close()
    ok('then it looks for another', until('look', 8) is not None); g.screenshot(path=out + '/look.png')
    p = start(8); ok('and finds it', until('', 6) is not None); t = until('closed over', 9); ok('closed in its menu', t is not None, t)
    ok('no errors in the page', not errors, errors); b.close()
print('away: FAILED' if bad else 'away: OK'); sys.exit(bool(bad))
