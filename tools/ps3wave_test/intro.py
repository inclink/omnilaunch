# The wave of the console turning on, with its real shaders, one picture every 1/30 s.   python3 intro.py <repo> <out> <hour> <frames>
import subprocess, sys, struct, os
root, out, hour, frames = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]); os.makedirs(out, exist_ok=True)
s = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "ours.py")).read()
head, loop = s.split("subprocess.check_call(", 1); head = head.replace("from cases import CASES, FRAMES\n", "")
exec(head)
here = os.path.dirname(os.path.abspath(__file__))
subprocess.check_call(["g++", "-std=gnu++20", "-O2", f"-I{root}/projects/menu/src", f"{here}/intro.cpp", f"{root}/projects/menu/src/cards/Ps3Wave.cpp", "-o", f"{out}/intro"])
p = subprocess.run([f"{out}/intro", hour, str(frames)], stdout=subprocess.PIPE); raw = p.stdout; o = 0
def take(n):
    global o; o += n; return raw[o - n:o]
for f in range(frames):
    ctrl, fres, bk, post, gauss = take(361 * 16 + 16), take(512), take(4 * 160 + 32), take(96), take(128); levels = struct.unpack("6f", take(24))
    ctx.disable(moderngl.BLEND); run("back", back, [], bk)
    light.use(); light.clear(); ctx.enable(moderngl.BLEND); ctx.blend_func = moderngl.ONE, moderngl.ONE; a, b = ubo(ctrl, 0), ubo(fres, 1); cloth.render(); a.release(); b.release(); ctx.disable(moderngl.BLEND)
    run("tone", screen, [T(back), T(light)], post); run("copy", pre, [T(screen)], struct.pack("4f", 1, 0, 0, 0)); no = bytes(16); run("copy", pyr[0], [T(pre)], no)
    for l in range(1, 6): run("copy", pyr[l], [T(pyr[l - 1])], no)
    for l in range(6): run("gauss", across[l], [T(pyr[l])], gauss + struct.pack("4f", 1 / (128 >> l), 0, 0, 0)); run("gauss", down[l], [T(across[l])], gauss + struct.pack("4f", 0, 1 / (64 >> l), 0, 0))
    run("sum", acc, [T(x) for x in down], struct.pack("8f", *(8 * l for l in levels), 0, 0)); run("show", final, [T(screen), T(acc)], post)
    im = np.frombuffer(final.read(components=3), "u1").reshape(720, 1280, 3)
    Image.fromarray(im).save(f"{out}/w{f:03}.png", compress_level=1)
print("intro:", "FAILED" if p.returncode else "ok"); sys.exit(p.returncode)
