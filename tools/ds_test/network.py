#!/usr/bin/env python3
"""A TV behind a home network made up here: how many pictures per second arrive,
and how old they are, by how many it asks for ahead. For tools/ds_test/tv.cpp.
   python3 network.py <the tv program> [one way ms] [jitter ms] [Mbit/s]"""
import socket, subprocess, sys, threading, time, random, collections
HELLO = b'P' if '-png' in sys.argv else b''; sys.argv = [a for a in sys.argv if a != '-png']
prog = sys.argv[1]; way, jitter, mbit = (float(x) for x in (sys.argv[2:5] + ['8', '10', '25'][len(sys.argv) - 2:]))
def recv(s, n):
    b = b''
    while len(b) < n:
        c = s.recv(n - len(b))
        if not c: raise EOFError
        b += c
    return b
def run(ahead, seconds=9):
    p = subprocess.Popen([prog, str(seconds + 3), 'move'], stdout=subprocess.PIPE, text=True)
    time.sleep(.6)
    s = socket.create_connection(('127.0.0.1', 8790)); s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 65536)
    rnd = random.Random(4); asks = collections.deque(); lock = threading.Condition(); done = False
    def later(t, b):
        with lock: asks.append((t, b)); lock.notify()
    def sender():
        last = 0
        while not done:
            with lock:
                while not asks and not done: lock.wait(.1)
                if done: return
                t, b = asks.popleft()
            time.sleep(max(0, t - time.time()))
            try: s.sendall(b)
            except OSError: return
    threading.Thread(target=sender, daemon=True).start()
    delay = lambda: (way + rnd.random() ** 3 * jitter * 3) / 1000
    later(time.time() + delay(), HELLO + b'N' * ahead)
    begin = time.time(); shown = []; sizes = []; free = begin
    came = collections.deque(); got = threading.Condition()
    def reader():
        try:
            while not done:
                h = recv(s, 8); n = int.from_bytes(h[4:8], 'little'); recv(s, n)
                with got: came.append((time.time(), n)); got.notify()
        except (EOFError, OSError): pass
    threading.Thread(target=reader, daemon=True).start()
    order = begin
    while time.time() - begin < seconds:
        with got:
            while not came: got.wait(1)
            t, n = came.popleft()
        if not n: later(time.time() + delay(), b'K'); continue
        order = first = max(t + delay(), order)           # TCP keeps the order
        first = max(first, free); free = first + n * 8 / mbit / 1e6
        time.sleep(max(0, first - time.time())); later(first + delay(), b'N')
        time.sleep(max(0, free - time.time()) + .005); shown.append(time.time()); sizes.append(n)
    done = True; s.close(); p.terminate(); p.wait()
    late = [t for t in shown if t > begin + 4]; gaps = sorted(b - a for a, b in zip(late, late[1:]))
    return len(late) / (seconds - 4), gaps[int(len(gaps) * .95)] * 1000, sum(sizes[-60:]) / len(sizes[-60:]) / 1024
for ahead in (2, 3, 4):
    f, g, k = run(ahead); print(f'ahead {ahead}: {f:.0f} per second, 19 of 20 within {g:.0f} ms, {k:.0f} KB', flush=True)
