#!/usr/bin/env python3
"""The icons of Prisma HOME since 4.3, drawn here (GPL-3.0; nobody else's art):
navy glass with the sign in Prisma's own colours, violet to blue.

    python3 tools/make_prisma_icons.py romfs/icons        (needs rsvg-convert)

  users, activity, receive, guide, updates, tv, album, music_player, controller,
  mii_editor, network, cards/browser      the tiles of System and Media (256 px)
  cards/{headphones,palette,monitor,drive,update,send,windows,warning,puzzle}   white, tinted (96)
  cards/tour/{phone,drive,folder,game_N,mini_N}                  the welcome
"""
import os
import subprocess
import sys

OUT = sys.argv[1] if len(sys.argv) > 1 else "romfs/icons"
defs='''<linearGradient id="sh" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".20"/><stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient><linearGradient id="page" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#16305F"/><stop offset="1" stop-color="#070C1C"/></linearGradient>
<linearGradient id="gl" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".20"/><stop offset="1" stop-color="#fff" stop-opacity=".05"/></linearGradient>
<linearGradient id="ed" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".55"/><stop offset=".5" stop-color="#fff" stop-opacity=".08"/><stop offset="1" stop-color="#fff" stop-opacity=".22"/></linearGradient>
<filter id="b40" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="26"/></filter><filter id="b8" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="9"/></filter>
<filter id="b3" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="3"/></filter>'''
defs += '<linearGradient id="pr" gradientUnits="userSpaceOnUse" x1="30" y1="30" x2="226" y2="226"><stop offset="0" stop-color="#C3B0FF"/><stop offset="1" stop-color="#5AA6FF"/></linearGradient>'
defs += '<linearGradient id="dv" gradientUnits="userSpaceOnUse" x1="20" y1="10" x2="180" y2="190"><stop offset="0" stop-color="#C3B0FF"/><stop offset="1" stop-color="#5AA6FF"/></linearGradient>'
o, cid = [], 0


def clip(*_):
    return ""


def lg(a, b, vert=False):
    global cid, defs
    cid += 1
    defs += f'<linearGradient id="g{cid}" x1="0" y1="0" x2="{0 if vert else 1}" y2="1"><stop offset="0" stop-color="{a}"/><stop offset="1" stop-color="{b}"/></linearGradient>'
    return f"url(#g{cid})"


SYM={
'headphones':'<path d="M36 156v-22a92 92 0 0 1 184 0v22"/><rect x="30" y="140" width="46" height="74" rx="20"/><rect x="180" y="140" width="46" height="74" rx="20"/>',
'users':'<circle cx="98" cy="96" r="40"/><path d="M28 200c6-36 34-56 70-56s64 20 70 56"/><path d="M160 58a40 40 0 0 1 4 77"/><path d="M190 152c22 8 36 25 40 48"/>',
'chart-bar':'<rect x="34" y="136" width="44" height="78" rx="16"/><rect x="106" y="88" width="44" height="126" rx="16"/><rect x="178" y="42" width="44" height="172" rx="16"/>',
'download-simple':'<path d="M128 36v112"/><path d="M84 106l36.500 36.500q7.500 7.500 15 0L172 106"/><path d="M36 156v28a30 30 0 0 0 30 30h124a30 30 0 0 0 30-30v-28"/>',
'book-open':'<path d="M128 76c-10-18-28-28-50-28H50a22 22 0 0 0-22 22v100a22 22 0 0 0 22 22h32c20 0 36 6 46 18 10-12 26-18 46-18h32a22 22 0 0 0 22-22V70a22 22 0 0 0-22-22h-28c-22 0-40 10-50 28z"/><path d="M128 78v130"/>',
'arrows-clockwise':'<path d="M40 120a88 88 0 0 1 150-55l26 27"/><path d="M216 44v48h-48"/><path d="M216 136a88 88 0 0 1-150 55l-26-27"/><path d="M40 212v-48h48"/>',
'monitor-play':'<rect x="28" y="42" width="200" height="140" rx="32"/><path d="M92 218h72"/><path d="M112 92v40q0 9 8 4.500l32-20q7-4.500 0-9l-32-20q-8-4.500-8 4.500z"/>',
'image':'<rect x="30" y="40" width="196" height="176" rx="36"/><circle cx="164" cy="94" r="15"/><path d="M34 172l44-44q14-14 28 0l72 78"/><path d="M144 168l16-15q13-12 26 0l36 32"/>',
'music-notes':'<circle cx="66" cy="186" r="30"/><circle cx="182" cy="164" r="30"/><path d="M96 186V80q0-15 14-18.500l80-20q22-5 22 14V164"/><path d="M96 112l116-28"/>',
'game-controller':'<path d="M82 62h92c28 0 44 18 49 44l13 66c5 28-28 44-47 23l-27-31H94l-27 31c-19 21-52 5-47-23l13-66c5-26 21-44 49-44z"/><path d="M90 92v36M72 110h36"/><path d="M154 110h30"/>',
'smiley':'<circle cx="128" cy="128" r="96"/><path d="M84 148c10 20 26 30 44 30s34-10 44-30"/><path d="M94 102v4M162 102v4" stroke-width="22"/>',
'wifi-high':'<path d="M28 104c56-54 144-54 200 0"/><path d="M62 142c38-36 94-36 132 0"/><path d="M96 178c19-17 45-17 64 0"/><path d="M128 210v.1" stroke-width="24"/>',
'globe-simple':'<g stroke-width="12.500"><circle cx="128" cy="128" r="98"/><ellipse cx="128" cy="128" rx="46" ry="98"/><path d="M128 30v196M30 128h196"/><path d="M46 76q82 26 164 0M46 180q82-26 164 0"/></g>',
'palette':'<path d="M128 32a96 96 0 1 0 0 192c18 0 26-12 24-28-2-20 10-32 28-32h18c18 0 26-14 26-36 0-54-42-96-96-96z"/><path d="M128 76v.1M82 102v.1M82 152v.1M174 102v.1" stroke-width="24"/>',
'puzzle':'<path d="M60 84h28a26 26 0 1 1 44 0h28q12 0 12 12v24a26 26 0 1 1 0 44v36q0 12-12 12H60q-12 0-12-12V96q0-12 12-12z"/>',
'monitor':'<rect x="28" y="42" width="200" height="140" rx="32"/><path d="M92 218h72"/>',
'hard-drive':'<rect x="26" y="74" width="204" height="108" rx="32"/><path d="M182 128v.1" stroke-width="24"/><path d="M70 128h56"/>',
'paper-plane-tilt':'<path d="M206 36L44 84c-16 5-18 24-4 32l62 36 36 62c8 14 27 12 32-4l48-162c4-9-4-15-12-12z"/><path d="M104 150l42-42"/>',
'browsers':'<rect x="30" y="86" width="150" height="128" rx="28"/><path d="M34 128h142"/><path d="M78 50q6-10 20-10h100a28 28 0 0 1 28 28v84q0 14-10 20"/>',
'warning':'<path d="M106 50q22-34 44 0l74 126q18 36-22 38H54q-40-2-22-38z"/><path d="M128 100v42"/><path d="M128 176v.1" stroke-width="22"/>',
}
SYM['usb']='<path d="M128 214V48"/><path d="M104 70l24-28 24 28"/><path d="M128 178l-46-26v-26"/><circle cx="82" cy="108" r="14"/><path d="M128 152l46-26v-14"/><rect x="160" y="80" width="28" height="28" rx="8"/><circle cx="128" cy="214" r="13" fill="currentColor"/>'
G = lambda: lg("#2A3963", "#18223F", True)


def cover(i,x,y,s):
    k=s/300
    q=clip(x,y,s,s,26);b=''
    R=lambda a,bb,v=True:f'<rect width="300" height="300" fill="{lg(a,bb,v)}"/>'
    if i==0: # planet
        b=R('#0A0F2B','#1C1147')+''.join(f'<circle cx="{(j*71)%300}" cy="{(j*47+13)%230}" r="{.8+(j%3)*.5}" fill="#fff" opacity="{.35+(j%4)*.15}"/>' for j in range(34))+f'<circle cx="205" cy="205" r="104" fill="#6E5BFF" opacity=".5" filter="url(#b40)"/><circle cx="205" cy="215" r="92" fill="{lg("#FFB08A","#5A2A8C")}"/><ellipse cx="205" cy="215" rx="150" ry="24" fill="none" stroke="#FFE1C9" stroke-opacity=".8" stroke-width="4" transform="rotate(-18 205 215)"/><path d="M114 200A92 92 0 0 1 292 185Q210 190 114 226z" fill="{lg("#FFB08A","#C2607F")}"/>'
    if i==1: # night road
        b=R('#120A2A','#E2557A')+f'<circle cx="150" cy="158" r="52" fill="{lg("#FFD27A","#FF6B7D",True)}"/><path d="M0 170L60 128 100 160 150 118 205 158 246 130 300 168V200H0z" fill="#2A1144"/><rect y="185" width="300" height="115" fill="#0D0820"/><path d="M146 185h8L262 300H38z" fill="#1B1236"/><path d="M149 192h2l3 22h-8zM145 226h10l5 28h-20zM138 266h24l7 34h-38z" fill="#FFC9A8"/><path d="M146 185L38 300M154 185L262 300" stroke="#FF7DA0" stroke-width="2.5"/>'
    if i==2: # mountains
        b=R('#F3C9A5','#8FB3C9')+f'<circle cx="212" cy="86" r="30" fill="#FFF3DF"/><path d="M0 168L70 92 118 140 172 74 240 150 300 112V300H0z" fill="#7D9DB5"/><path d="M0 206L62 160 120 200 190 138 300 214V300H0z" fill="#466A86"/><path d="M0 250L90 200 170 246 238 208 300 240V300H0z" fill="#1E3B54"/><path d="M0 282Q90 250 170 278T300 270V300H0z" fill="#0E2234"/>'
    if i==3: # sea
        b=R('#062A3F','#0B7C8C')+f'<circle cx="150" cy="20" r="120" fill="#7CF0E4" opacity=".35" filter="url(#b40)"/>'+''.join(f'<path d="M{70+j*55} 0L{20+j*62} 300H{60+j*66}L{92+j*55} 0z" fill="#fff" opacity=".06"/>' for j in range(4))+'<path d="M0 238Q60 214 120 240T300 228V300H0z" fill="#063043"/><path d="M96 150q34-30 78-8l26-18-6 26 8 24-28-14q-46 18-78-10z" fill="#02161F"/><path d="M0 270Q80 246 160 268T300 262V300H0z" fill="#031C28"/>'
    if i==4: # city
        b=R('#0B1026','#28407F')+'<circle cx="224" cy="74" r="26" fill="#E8F0FF"/>'
        for z,(c,off) in enumerate([('#1D2F62',120),('#121D42',160),('#080D20',206)]):
            for j in range(9):
                h=(j*53+z*37)%70;b+=f'<rect x="{j*36-z*9}" y="{off+h*.8}" width="32" height="220" fill="{c}"/>'
                if z: b+=''.join(f'<rect x="{j*36-z*9+6+(m%2)*12}" y="{off+h*.8+12+(m//2)*17}" width="6" height="7" fill="#FFD48A" opacity="{.85 if (m*7+j*3+z)%4==0 else 0}"/>' for m in range(10))
    if i==5: # crystal
        b=R('#170B2E','#04060F')+f'<circle cx="150" cy="150" r="80" fill="#8C5BFF" opacity=".7" filter="url(#b40)"/><path d="M150 52L196 122 150 248z" fill="#6A3FE0"/><path d="M150 52L104 122 150 248z" fill="#B79BFF"/><path d="M150 52L196 122 150 142 104 122z" fill="#E6DBFF"/><path d="M0 262L60 226 110 268 190 262 244 222 300 258V300H0z" fill="#05050D"/>'
    o.append(f'<g {q}><g transform="translate({x} {y}) scale({k})">{b}</g></g><rect x="{x+.7}" y="{y+.7}" width="{s-1.4}" height="{s-1.4}" rx="25" fill="none" stroke="#fff" stroke-opacity=".16" stroke-width="1.4"/>')
_c = cover


def cover2(i,x,y,s):
    if i<6: return _c(i,x,y,s)
    q=clip(x,y,s,s,26);k=s/300;R=lambda a,b:f'<rect width="300" height="300" fill="{lg(a,b,True)}"/>'
    if i==6:
        b=R('#1A0B14','#7A2433')+f'<circle cx="150" cy="120" r="78" fill="#FF6A4D" opacity=".45" filter="url(#b40)"/><circle cx="150" cy="120" r="66" fill="{lg("#FFB27A","#E4483F",True)}"/><path d="M0 236L70 214V300H0zM300 226L230 210V300H300z" fill="#2B0C18"/><path d="M84 300V178h8v-10h8v10h8v-10h8v10h6V120l16-30 16 30v52h10v-10h8v10h8v-10h8v10h8v128z" fill="#14060D"/><path d="M134 140h8v14h-8zM98 200h7v12h-7zM166 196h7v12h-7z" fill="#FFC98A"/><path d="M0 262Q80 240 160 262T300 256V300H0z" fill="#0B0307"/>'
    else:
        b=R('#04121A','#0B2A33')+'<path d="M-20 120Q60 20 140 90T320 40V130Q230 90 150 150T-20 190z" fill="#38F2B0" opacity=".55" filter="url(#b8)"/><path d="M-20 90Q80 10 170 60T320 10V60Q230 50 150 100T-20 130z" fill="#7A7BFF" opacity=".5" filter="url(#b8)"/>'+''.join(f'<path d="M{j*34-10} 300V{232-(j*29)%44}l-0 0L{j*34+8} {190-(j*29)%44}L{j*34+26} {232-(j*29)%44}V300z" fill="{"#03141A" if j%2 else "#082630"}"/>' for j in range(10))+'<path d="M0 274Q90 256 180 276T300 268V300H0z" fill="#DDF3F2" opacity=".9"/>'
    o.append(f'<g {q}><g transform="translate({x} {y}) scale({k})">{b}</g></g><rect x="{x+.7}" y="{y+.7}" width="{s-1.4}" height="{s-1.4}" rx="25" fill="none" stroke="#fff" stroke-opacity=".20" stroke-width="1.4"/>')


def dev2(kind,x,y,s):
    k=s/200;st='stroke="url(#dv)" stroke-width="3.4"'
    if kind=='celular':
        b=f'<rect x="52" y="8" width="96" height="184" rx="24" fill="{G()}" {st}/><rect x="86" y="21" width="28" height="7" rx="3.5" fill="#8FA8FF"/><rect x="82" y="176" width="36" height="4" rx="2" fill="#8FA8FF"/>'
    if kind=='almacenamiento_externo':
        b=f'<rect x="48" y="14" width="104" height="172" rx="24" fill="{G()}" {st}/><g transform="translate(62 38) scale(.297)" fill="none" stroke="url(#pr)" stroke-width="14" stroke-linecap="round" stroke-linejoin="round">{SYM["usb"]}</g><circle cx="100" cy="158" r="5.500" fill="#4BE38A"/>'
    if kind=='carpeta':
        b=f'<path d="M14 56a18 18 0 0 1 18-18h36q9 0 15 7l12 13h73a18 18 0 0 1 18 18v68a18 18 0 0 1-18 18H32a18 18 0 0 1-18-18z" fill="{G()}" {st} stroke-linejoin="round"/><path d="M16 86h168" {st}/>'
    o.append(f'<g transform="translate({x} {y}) scale({k})">{b}</g>')


def sym(n, x, y, s, w=13, stroke="#fff"):
    o.append(f'<g fill="none" stroke="{stroke}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round" transform="translate({x-s/2} {y-s/2}) scale({s/256})">{SYM[n]}</g>')


def save(name, size, box):
    path = os.path.join(OUT, name + ".png")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{box}"><defs>{defs}</defs>{"".join(o)}</svg>'
    subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size), "-o", path], input=svg.encode(), check=True)
    o.clear()


TILES = {"users": "users", "activity": "chart-bar", "receive": "download-simple", "guide": "book-open", "updates": "arrows-clockwise", "tv": "monitor-play",
         "album": "image", "music_player": "music-notes", "controller": "game-controller", "mii_editor": "smiley", "network": "wifi-high", "cards/browser": "globe-simple"}
WHITE = {"headphones": "headphones", "palette": "palette", "monitor": "monitor", "drive": "hard-drive", "update": "arrows-clockwise", "send": "paper-plane-tilt", "windows": "browsers", "warning": "warning", "puzzle": "puzzle"}
for name, sign in TILES.items():
    o.append(f'<rect width="256" height="256" fill="{lg("#26345A", "#18223F", True)}"/>')
    sym(sign, 128, 128, 133, 13, "url(#pr)")
    save(name, 256, "0 0 256 256")
for name, sign in WHITE.items():
    sym(sign, 48, 48, 84, 17)
    save("cards/" + name, 96, "0 0 96 96")
for i in range(8):
    for name, size in (("game", 176), ("mini", 48)):  # textures have no mipmaps
        cover2(i, 0, 0, 300)
        o[-1] = o[-1].split('<rect x="0.7"')[0]  # its edge is drawn by the menu
        save(f"cards/tour/{name}_{i}", size, "0 0 300 300")
for name, kind in {"phone": "celular", "drive": "almacenamiento_externo", "folder": "carpeta"}.items():
    dev2(kind, 0, 0, 200)
    save("cards/tour/" + name, 144, "0 0 200 200")
