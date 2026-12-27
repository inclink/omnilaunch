#!/usr/bin/env python3
"""The page of the second screen in a real browser against PrismaTv.cpp (tv.cpp):
what is seen, the other screen, the finger, two devices at once, and that other
pages cannot get in.   python3 page.py <the tv program> <folder for the pictures>"""
import subprocess, sys, time, threading, urllib.request, urllib.error, os
from playwright.sync_api import sync_playwright
prog, out = sys.argv[1], sys.argv[2]; os.makedirs(out, exist_ok=True)
p = subprocess.Popen([prog, '40', 'move'], stdout=subprocess.PIPE, text=True); said = []
threading.Thread(target=lambda: [said.append(l.strip()) for l in p.stdout], daemon=True).start()
U = 'http://127.0.0.1:8080/'; time.sleep(.5)
def ok(name, good, more=''):
    print(('ok     ' if good else 'FAILED ') + name, more, flush=True)
    if not good: ok.bad = True
ok.bad = False
def code(url, **h):
    try: return urllib.request.urlopen(urllib.request.Request(url, headers=h), timeout=5).status
    except urllib.error.HTTPError as e: return e.code
ok('another name for the console is refused', code(U, Host='evil.example') == 403)
ws = {'Upgrade': 'websocket', 'Connection': 'Upgrade', 'Sec-WebSocket-Key': 'dGhlIHNhbXBsZSBub25jZQ==', 'Sec-WebSocket-Version': '13'}
ok('another page is refused', code(U + 'ws', Origin='http://evil.example', **ws) == 404)
dot = "(()=>{const c=document.getElementById('s').getContext('2d'),d=(x,y)=>Array.from(c.getImageData(x,y,1,1).data).slice(0,3);return [d(10,10),d(200,40),d(70,100)]})()"
near = lambda a, b: all(abs(x - y) < 40 for x, y in zip(a, b))
with sync_playwright() as w:
    b = w.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--no-sandbox'])
    phone = b.new_context(viewport={'width': 390, 'height': 780}, device_scale_factor=2, has_touch=True, is_mobile=True, locale='es-MX').new_page()
    errors = []; phone.on('pageerror', lambda e: errors.append(str(e))); phone.goto(U); time.sleep(2)
    d = phone.evaluate(dot); ok('the top screen arrives', near(d[0], (255, 0, 0)) and not near(d[2], (20, 200, 60)), d); phone.screenshot(path=out + '/phone_top.png')
    phone.tap('#x'); time.sleep(1); d = phone.evaluate(dot); ok('the other screen', d[1][1] > 70 and d[1][0] < 120 and d[1][2] < 90, d)
    r = phone.evaluate("(()=>{const r=document.getElementById('s').getBoundingClientRect();return [r.left,r.top,r.width,r.height]})()")
    n = len(said); phone.touchscreen.tap(r[0] + r[2] * 128.5 / 256, r[1] + r[3] * 96.5 / 192); time.sleep(.5)
    t = [x for x in said[n:] if 'finger' in x or 'up after' in x]; ok('a quick tap lasts a few frames, in its place', t[:1] == ['finger 128,96'] and len(t) == 2 and int(t[1].split()[2]) >= 3, t)
    n = len(said); c = phone.context.new_cdp_session(phone)
    P = lambda x, y: [{'x': r[0] + r[2] * x / 256, 'y': r[1] + r[3] * y / 192}]
    c.send('Input.dispatchTouchEvent', {'type': 'touchStart', 'touchPoints': P(20.5, 20.5)})
    for i in range(1, 11): c.send('Input.dispatchTouchEvent', {'type': 'touchMove', 'touchPoints': P(20.5 + i * 20, 20.5 + i * 15)}); time.sleep(.03)
    c.send('Input.dispatchTouchEvent', {'type': 'touchEnd', 'touchPoints': []}); time.sleep(.3)
    t = [x for x in said[n:] if 'finger' in x or 'up after' in x]; ok('a line', t[0] == 'finger 20,20' and t[-2] == 'finger 220,170' and len(t) > 6, t)
    time.sleep(.5); phone.screenshot(path=out + '/phone_touch.png')
    tv = b.new_context(viewport={'width': 1280, 'height': 720}, user_agent='Mozilla/5.0 (SMART-TV; Linux; Tizen 6.5) AppleWebKit/537.36 Chrome/85 Safari/537.36').new_page()
    tv.on('pageerror', lambda e: errors.append(str(e))); tv.goto(U); time.sleep(1); tv.keyboard.press('ArrowRight'); time.sleep(3)
    d = tv.evaluate(dot); e = phone.evaluate(dot); ok('a TV and a phone, each with its own', not near(d[1], e[1]) and 'away: 3 (TV 1, phone 1)' in said, (d[1], e[1])); tv.screenshot(path=out + '/tv.png')
    print('       the TV says', tv.inner_text('#n'))
    phone.set_viewport_size({'width': 780, 'height': 390}); time.sleep(.6); phone.screenshot(path=out + '/phone_side.png')
    c.send('Input.dispatchTouchEvent', {'type': 'touchStart', 'touchPoints': [{'x': 390, 'y': 200}]}); time.sleep(.2); n = len(said); phone.close(); time.sleep(3.6)
    ok('it leaves with the finger down: the finger goes up', any('up after' in x for x in said[n:]) and any('phone' in x and 'left' in x for x in said[n:]))
    two = b.new_context(viewport={'width': 390, 'height': 780}).new_page(); two.goto(U); time.sleep(1); n = len(said)
    three = b.new_context(viewport={'width': 390, 'height': 780}).new_page(); three.goto(U); time.sleep(4)
    print('       ', [x for x in said[n:] if 'took' in x], tv.is_visible('#w'), two.is_visible('#w'), three.is_visible('#w'))
    ok('a third one: the oldest leaves its place and is told', sum('took its place' in x for x in said[n:]) == 1 and tv.is_visible('#w') and not two.is_visible('#w') and not three.is_visible('#w'))
    three.close(); time.sleep(.3); tv.keyboard.press('Enter'); time.sleep(1); ok('and comes back when asked', not tv.is_visible('#w')); two.close()
    p.terminate(); p.wait()
    time.sleep(1.5); tv.screenshot(path=out + '/tv_waits.png'); ok('without the console it waits', tv.is_visible('#w'))
    p = subprocess.Popen([prog, '6', 'move'], stdout=subprocess.DEVNULL); time.sleep(3.5); ok('and comes back by itself', not tv.is_visible('#w')); p.terminate()
    ok('no errors in the page', not errors, errors); b.close()
print('\n'.join('       ' + x for x in said if 'pictures' in x)); print('page: FAILED' if ok.bad else 'page: OK'); sys.exit(ok.bad)
