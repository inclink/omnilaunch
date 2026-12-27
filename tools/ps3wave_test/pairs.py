# No arithmetic issued in the same cycle as a texture read (3.4): the console lost the blue of the wave that way.
#   python3 pairs.py <uam> <envydis> [shaders]      github.com/devkitPro/uam and github.com/envytools/envytools
import glob, os, re, subprocess, sys, tempfile
UAM, D = sys.argv[1:3]; ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
T = tempfile.mkdtemp(); bad = 0
for src in sys.argv[3:] or sorted(glob.glob(ROOT + "/shaders/*.glsl")):
    subprocess.run([UAM, "-s", "vert" if "_vsh" in src else "frag", "-o", T + "/x.dksh", "-r", T + "/x.bin", src], check=True)
    o = re.sub(r"\x1b\[[0-9;]*m", "", subprocess.run([D, "-m", "gm107", "-w", "-i", "-n", T + "/x.bin"], capture_output=True, text=True).stdout)
    how, ins = [], []
    for l in o.splitlines():
        t = l[29:].strip()
        if t.startswith("sched"): how = re.findall(r"\((.*?)\)", t); k = 0; continue
        ins.append((how[k] if k < len(how) else "", t)); k += 1
    for (h, a), (_, b) in zip(ins, ins[1:]):
        if "st 0x0 yl" in h and re.match(r"(C )?\s*(tex|tld)", b): bad += 1; print(os.path.basename(src), "|", a, "||", b)
print("all good" if not bad else f"{bad} to separate"); sys.exit(bad)
