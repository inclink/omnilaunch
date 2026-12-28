# Prisma's wave with its real shaders (shaders/ps3_*.glsl) and numbers (Ps3Wave.cpp) on the PC's OpenGL, set up
# as deko3d is (row 0 on top, depth 0 to 1), next to the original's pictures.   python3 ours.py <repo> <out folder>
import ctypes, struct, subprocess, sys
import moderngl, numpy as np
from PIL import Image
from cases import CASES, FRAMES
root, out = sys.argv[1], sys.argv[2]
ctx = moderngl.create_standalone_context(backend="egl")
egl = ctypes.CDLL("libEGL.so.1"); egl.eglGetProcAddress.restype = ctypes.c_void_p
ctypes.CFUNCTYPE(None, ctypes.c_uint, ctypes.c_uint)(egl.eglGetProcAddress(b"glClipControl"))(0x8CA2, 0x935F)  # UPPER_LEFT, ZERO_TO_ONE
src = lambda n: open(f"{root}/shaders/ps3_{n}.glsl").read()
def fix(s): i = s.index("#version"); return "#version 450\n" + s[i:].split("\n", 1)[1]
prog = lambda v, f: ctx.program(vertex_shader=fix(src(v + "_vsh")), fragment_shader=fix(src(f + "_fsh")))
wave = prog("wave", "wave"); passes = {n: prog("pass", n) for n in ("back", "tone", "copy", "gauss", "sum", "show")}
M = 128
net = ctx.buffer(np.array([(x, y) for y in range(M) for x in range(M)], "f4").tobytes())
q = lambda x, y: M * y + x
idx = ctx.buffer(np.array([i for y in range(M - 1) for x in range(M - 1) for i in (q(x, y), q(x, y + 1), q(x + 1, y), q(x, y + 1), q(x + 1, y), q(x + 1, y + 1))], "u2").tobytes())
cloth = ctx.vertex_array(wave, [(net, "2f", "inCell")], idx, index_element_size=2)
tri = ctx.buffer(np.array([-1, -1, 3, -1, -1, 3], "f4").tobytes())
full = {n: ctx.vertex_array(p, [(tri, "2f", "inPos")]) for n, p in passes.items()}
def target(w, h, n=4, t="f2"):
    tex = ctx.texture((w, h), n, dtype=t); tex.repeat_x = tex.repeat_y = False; tex.filter = (moderngl.LINEAR, moderngl.LINEAR); return ctx.framebuffer([tex])
T = lambda f: f.color_attachments[0]
def ubo(b, at): u = ctx.buffer(b); u.bind_to_uniform_block(at); return u
def run(name, to, texs, data):
    to.use(); [t.use(i) for i, t in enumerate(texs)]; k = ubo(data, 1); full[name].render(); k.release()
back, light = target(64, 32), target(1280, 720, 2, "f1"); screen, final = target(1280, 720, 4, "f1"), target(1280, 720, 4, "f1")
pre, acc = target(128, 540, t="nu2"), target(128, 64, t="nu2"); pyr, across, down = ([target(128 >> l, 64 >> l, t="nu2") for l in range(6)] for _ in range(3))
subprocess.check_call(["g++", "-std=gnu++20", "-O2", f"-I{root}/projects/menu/src", "ours.cpp", f"{root}/projects/menu/src/cards/Ps3Wave.cpp", "-o", f"{out}/ours"])
bad = 0
for name, theme, date in CASES:
    d, t = date.split("T"); h = int(t[:2]) + int(t[3:5]) / 60
    raw = subprocess.check_output([f"{out}/ours", theme, str(h), str(int(d[5:7]) - 1), d[8:], str(FRAMES)]); o = 0
    def take(n):
        global o; o += n; return raw[o - n:o]
    ctrl, fres, bk, post, gauss = take(361 * 16 + 16), take(512), take(4 * 160 + 32), take(96), take(128); levels = struct.unpack("6f", take(24))
    ctx.disable(moderngl.BLEND); run("back", back, [], bk)
    light.use(); light.clear(); ctx.enable(moderngl.BLEND); ctx.blend_func = moderngl.ONE, moderngl.ONE; a, b = ubo(ctrl, 0), ubo(fres, 1); cloth.render(); ctx.disable(moderngl.BLEND)
    run("tone", screen, [T(back), T(light)], post); run("copy", pre, [T(screen)], struct.pack("4f", 1, 0, 0, 0)); no = struct.pack("4f", 0, 0, 0, 0); run("copy", pyr[0], [T(pre)], no)
    for l in range(1, 6): run("copy", pyr[l], [T(pyr[l - 1])], no)
    for l in range(6): run("gauss", across[l], [T(pyr[l])], gauss + struct.pack("4f", 1 / (128 >> l), 0, 0, 0)); run("gauss", down[l], [T(across[l])], gauss + struct.pack("4f", 0, 1 / (64 >> l), 0, 0))
    run("sum", acc, [T(x) for x in down], struct.pack("8f", *(8 * l for l in levels), 0, 0)); run("show", final, [T(screen), T(acc)], post)
    im = np.frombuffer(final.read(components=3), "u1").reshape(720, 1280, 3); Image.fromarray(im).save(f"{out}/{name}-prisma.png")
    ref = np.array(Image.open(f"{out}/{name}-original.png").convert("RGB")).astype(int); df = np.abs(ref - im.astype(int))
    print(f"{name}: average difference {df.mean():.2f} of 255, worst {df.max()}, over 12: {100 * (df.max(2) > 12).mean():.2f} %"); bad += df.mean() > 2.5
print("all good" if not bad else f"{bad} do not look the same"); sys.exit(int(bad))
