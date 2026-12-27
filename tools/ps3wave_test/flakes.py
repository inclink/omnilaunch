# The flakes alone over black, ours with their real shaders and the original in Chrome: how many there are and how much
# light they give. They are born at random, so the two pictures are alike, not equal.
#   python3 flakes.py <repo> <ps3xmbwave folder> <out folder>
import base64, struct, subprocess, sys
import ctypes, moderngl, numpy as np
from PIL import Image
from playwright.sync_api import sync_playwright
root, src, out = sys.argv[1:4]; FRAMES = 900; SETS = ["base", "yoake", "day", "higure", "night", "music"]
subprocess.check_call(["g++", "-std=gnu++20", "-O2", "-Wall", "-Wextra", f"-I{root}/projects/menu/src", "flakes.cpp", *(f"{root}/projects/menu/src/cards/{n}.cpp" for n in ("Ps3Wave", "Ps3Flakes")), "-o", f"{out}/flakes"])
ctx = moderngl.create_standalone_context(backend="egl")
egl = ctypes.CDLL("libEGL.so.1"); egl.eglGetProcAddress.restype = ctypes.c_void_p
ctypes.CFUNCTYPE(None, ctypes.c_uint, ctypes.c_uint)(egl.eglGetProcAddress(b"glClipControl"))(0x8CA2, 0x935F)
def glsl(n): s = open(f"{root}/shaders/ps3_flake_{n}.glsl").read(); return "#version 450\n" + s[s.index("#version"):].split("\n", 1)[1]
prog = ctx.program(vertex_shader=glsl("vsh"), fragment_shader=glsl("fsh"))
corner = ctx.buffer(np.array([-1, -1, 1, -1, -1, 1, 1, 1], "f4").tobytes()); one = ctx.buffer(struct.pack("4f", 1, 0, 0, 0)); fbo = ctx.simple_framebuffer((1280, 720))
light = {}
for name in SETS:
    raw = subprocess.run([f"{out}/flakes", name, str(FRAMES)], stdout=subprocess.PIPE, check=True).stdout
    va = ctx.vertex_array(prog, [(corner, "2f", "inCorner"), (ctx.buffer(raw), "4f 4f 3f 3f/i", "inAt", "inAcross", "inUp", "inColour")])
    fbo.use(); fbo.clear(); ctx.enable(moderngl.BLEND); ctx.blend_func = moderngl.ONE, moderngl.ONE; one.bind_to_uniform_block(1)
    va.render(moderngl.TRIANGLE_STRIP, vertices=4, instances=len(raw) // 56)
    im = np.frombuffer(fbo.read(components=3), "u1").reshape(720, 1280, 3); light[name] = im; Image.fromarray(im).save(f"{out}/flakes-{name}-prisma.png")
bad = 0
with sync_playwright() as p:
    b = p.chromium.launch(args=["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"]); pg = b.new_page()
    pg.add_init_script("window.requestAnimationFrame = () => 0;"); pg.goto(f"file://{src}/index.html?ui=off")
    base = lambda f, n: pg.evaluate("([s, n]) => { const was = window[n]; (0, eval)(s); window[n + '_BASE'] = window[n]; window[n] = was; }", [open(f"{src}/{f}").read().split(f"window.{n}_META")[0], n])
    base("spline-settings.js", "SPLINE_SETTINGS"); base("particles-settings.js", "PARTICLE_SETTINGS")
    for name in SETS:
        url, count = pg.evaluate("""([theme, frames]) => {
            Object.assign(SPLINE_SETTINGS, SPLINE_SETTINGS_BASE, WAVE_THEMES[theme] || {}); Object.assign(PARTICLE_SETTINGS, PARTICLE_SETTINGS_BASE, PARTICLE_THEMES[theme] || {}, {videoOutput: '720'});
            const c = document.createElement('canvas'); c.width = 1280; c.height = 720; const gl = c.getContext('webgl2', {alpha: false, antialias: false, preserveDrawingBuffer: true});
            const wave = window.createSplineLayer(gl, c).surface.wave, N = 128, surface = {mesh: null, aspect: 16 / 9};
            const layer = createParticlesLayer(gl, c, {surface}); gl.viewport(0, 0, 1280, 720); gl.clearColor(0, 0, 0, 1);
            for (let i = 1; i <= frames; i++) { wave.update(SPLINE_SETTINGS, 1 / 60, 16 / 9); surface.mesh = wave.mesh || wave.vertices || wave.output; gl.clear(gl.COLOR_BUFFER_BIT); layer.render(i / 60, 1 / 60, null, 1); }
            const u = c.toDataURL('image/png'), n = layer.system.count; gl.getExtension('WEBGL_lose_context').loseContext(); return [u, n]; }""", [name, FRAMES])
        f = f"{out}/flakes-{name}-original.png"; open(f, "wb").write(base64.b64decode(url.split(",")[1])); ref = np.array(Image.open(f).convert("RGB"))
        a, o = light[name].astype(float), ref.astype(float); r = a.mean() / max(o.mean(), 1e-6)
        print(f"{name}: original alive {count}; light {o.mean():.3f}, ours {a.mean():.3f} ({r:.2f}); lit {100 * (o.max(2) > 20).mean():.2f} % and {100 * (a.max(2) > 20).mean():.2f} %; colour {o.mean((0, 1)).round(2)} {a.mean((0, 1)).round(2)}", flush=True)
        bad += not 0.7 < r < 1.4
    b.close()
print("all good" if not bad else f"{bad} do not look alike"); sys.exit(int(bad))
