#!/usr/bin/env python3
"""How even the page looks behind a Wi-Fi that delivers in bunches: of each 100
refreshes of the browser, in how many the picture stood still and how many
pictures were never seen.   python3 even.py <the tv program> [ms] [jitter ms] [Mbit/s] [pages]"""
import asyncio, random, subprocess, sys, time, threading
from playwright.sync_api import sync_playwright
prog = sys.argv[1]; way, jitter, mbit, pages = (float(x) for x in (sys.argv[2:6] + ['4', '14', '30', '1'][len(sys.argv) - 2:]))
async def pipe(r, w, rnd, slow):
    q = asyncio.Queue(); loop = asyncio.get_event_loop(); order = 0; free = 0
    async def out():
        while True:
            t, b = await q.get()
            if b is None: w.close(); return
            await asyncio.sleep(max(0, t - loop.time()))
            try: w.write(b); await w.drain()
            except OSError: return
    asyncio.ensure_future(out()); hold = 0
    while True:
        try: b = await r.read(16384)
        except Exception: b = b''
        t = loop.time()
        if not b: await q.put((t, None)); return
        if t > hold + .1 and rnd.random() < .12: hold = t + jitter * (1 + rnd.random()) / 1000   # the air is busy: it waits, then all at once
        order = max(order, t + way / 1000, hold + way / 1000)
        if slow: free = max(free, order) + len(b) * 8 / mbit / 1e6; order = free
        await q.put((order, b))
async def server():
    rnd = random.Random(7)
    async def one(r, w):
        r2, w2 = await asyncio.open_connection('127.0.0.1', 8080)
        await asyncio.gather(pipe(r, w2, rnd, False), pipe(r2, w, rnd, True), return_exceptions=True)
    await (await asyncio.start_server(one, '127.0.0.1', 9000)).serve_forever()
threading.Thread(target=lambda: asyncio.run(server()), daemon=True).start()
p = subprocess.Popen([prog, '20', 'move'], stdout=subprocess.PIPE, text=True); said = []; threading.Thread(target=lambda: [said.append(x) for x in p.stdout], daemon=True).start(); time.sleep(.5)
hook = """(()=>{let n=0;window.R={still:0,lost:0,all:0,on:false};const d=CanvasRenderingContext2D.prototype.drawImage;CanvasRenderingContext2D.prototype.drawImage=function(...a){n++;return d.apply(this,a)};
let was=0;(function f(){setTimeout(()=>0);requestAnimationFrame(f);if(R.on){R.all++;const k=n-was;if(k==0)R.still++;else R.lost+=k-1}was=n})()})()"""
with sync_playwright() as w:
    b = w.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--no-sandbox']); t = []
    for i in range(int(pages)):
        g = b.new_context(viewport={'width': 640, 'height': 480}).new_page(); g.add_init_script(hook); g.goto('http://127.0.0.1:9000/'); t.append(g)
    time.sleep(4); [g.evaluate('R.on=true') for g in t]; time.sleep(9)
    for g in t: r = g.evaluate('R'); print(f"{prog.split('/')[-1]}: stood still {100 * r['still'] / r['all']:.1f}, never seen {100 * r['lost'] / r['all']:.1f}, of {r['all']} refreshes")
    b.close()
p.terminate(); print(''.join(x for x in said if 'there:' in x and 'shown' in x)[-420:])
