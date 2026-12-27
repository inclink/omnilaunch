# The original (Nagare's ps3xmbwave/ page), one frame for each case, in Chrome: what ours is compared with.
#   python3 original.py <ps3xmbwave folder> <out folder>
import base64, sys
from cases import CASES, FRAMES
from playwright.sync_api import sync_playwright
src, out = sys.argv[1], sys.argv[2]
with sync_playwright() as p:
    b = p.chromium.launch(args=["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"])
    pg = b.new_page()
    pg.add_init_script("window.requestAnimationFrame = () => 0;")
    pg.goto(f"file://{src}/index.html?ui=off")
    # The page starts with the console's own start, which writes into its settings: the base set again, from its file.
    pg.evaluate("(s) => { const was = window.SPLINE_SETTINGS; (0, eval)(s); window.BASE = window.SPLINE_SETTINGS; window.SPLINE_SETTINGS = was; }",
                open(f"{src}/spline-settings.js").read().split("window.SPLINE_SETTINGS_META")[0])
    for name, theme, date in CASES:
        url = pg.evaluate("""([theme, date, frames]) => {
            Object.assign(window.SPLINE_SETTINGS, window.BASE, theme === 'base' ? {} : window.WAVE_THEMES[theme], {gradientPreset: 'auto'});
            const c = document.createElement('canvas'); c.width = 1280; c.height = 720;
            const gl = c.getContext('webgl2', {alpha: false, antialias: false, preserveDrawingBuffer: true});
            const layer = window.createSplineLayer(gl, c);
            for (let i = 0; i < frames; i++) layer.surface.wave.update(window.SPLINE_SETTINGS, 1 / 60, 16 / 9);
            layer.render(0, {date: new Date(date), seconds: 0, serial: 1}, 'none', null, 1);
            const u = c.toDataURL('image/png'); gl.getExtension('WEBGL_lose_context').loseContext(); return u; }""", [theme, date, FRAMES])
        open(f"{out}/{name}-original.png", "wb").write(base64.b64decode(url.split(",")[1]))
        print("original", name, flush=True)
    b.close()
