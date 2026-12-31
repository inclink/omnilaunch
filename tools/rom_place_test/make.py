import sys, os, zipfile, struct
o = sys.argv[1]; d = o + '/in'; os.makedirs(d)
want = {}
def f(name, data, to=''): open(f'{d}/{name}', 'wb').write(data); want[name] = to
def z(name, inside, to=''):
    with zipfile.ZipFile(f'{d}/{name}', 'w') as a:
        for n in inside: a.writestr(n, b'x' * 50)
    want[name] = to
def iso(system, raw=False, extra=b''):
    pvd = b'\x01CD001\x01\0' + system.ljust(32)
    if not raw: return b'\0' * 0x8000 + pvd + b'\0' * 2000 + extra
    return b'\0' * (0x9310 + 8) + pvd + b'\0' * 2000 + extra
def pbp(data): return b'\0PBP' + b'\0' * 32 + struct.pack('<I', 0x100) + b'\0' * (0x100 - 0x28) + data
def chd(tag, version=5):
    h = bytearray(124); h[:8] = b'MComprHD'; h[15] = version; h[48:56] = struct.pack('>Q', 200)
    return bytes(h) + b'\0' * 76 + tag + b'\0' * 40
gen = b'\0' * 0x100 + b'SEGA GENESIS    ' + b'\0' * 100
f('Kirby (USA).nds', b'x', 'nds/Kirby (USA).nds'); f('Same.nds', b'x', 'nds/Same (2).nds')
f('Mario.SFC', b'x', 'sfc/Mario.SFC'); f('Advance.gba', b'x', 'gba/Advance.gba'); f('Sixty.z64', b'x', 'n64/Sixty.z64')
f('Zelda.nes', b'x', 'nes/Zelda.nes'); f('Tetris.GB', b'x', 'gb/Tetris.GB'); f('Crystal.gbc', b'x', 'gb/Crystal.gbc'); z('Mega.zip', ['Mega.nes'], 'nes/Mega.zip'); z('Red.zip', ['Red.gb', 'x.txt'], 'gb/Red.zip')
z('Zipped DS.zip', ['Zipped.nds', 'readme.txt'], 'nds/Zipped DS.zip'); z('Zipped SNES.zip', ['a.smc'], 'sfc/Zipped SNES.zip')
z('pack.zip', ['a.nds', 'b.gba']); z('photos.zip', ['a.jpg']); f('broken.zip', b'PK\3\4zzz')
z('mslug.zip', ['201-p1.p1'], 'arcade/mslug.zip')
f('README.md', b'# hello'); f('Sonic.md', gen, 'genesis/Sonic.md'); f('Sonic2.bin', gen, 'genesis/Sonic2.bin'); f('firmware.bin', b'\0' * 70000)
f('God.iso', iso(b'PSP GAME'), 'psp/God.iso'); f('ps2.iso', iso(b'PLAYSTATION')); f('linux.iso', iso(b'LINUX'))
f('Crash.pbp', pbp(b'PSISOIMG0000'), 'ps1/Crash.pbp'); f('homebrew.pbp', pbp(b'\0PSAR'), 'psp/homebrew.pbp')
f('disc.chd', chd(b'CHT2'), 'ps1/disc.chd'); f('dvd.chd', chd(b'DVD '), 'psp/dvd.chd'); f('hd.chd', chd(b'GDDD'))
one = iso(b'PLAYSTATION', True)
f('Spyro.bin', one, 'ps1/Spyro.bin'); f('Spyro.cue', b'FILE "Spyro.bin" BINARY\r\n  TRACK 01 MODE2/2352\r\n', 'ps1/Spyro.cue')
f('Alone.bin', one)
f('Wip.cue', b'FILE "Wip (Track 1).bin" BINARY\nFILE "Wip (Track 2).bin" BINARY\n', 'ps1/Wip/Wip.cue')
f('Wip (Track 1).bin', one, 'ps1/Wip/Wip (Track 1).bin'); f('Wip (Track 2).bin', b'\0' * 9000, 'ps1/Wip/Wip (Track 2).bin')
f('FF.m3u', b'FF1.cue\nFF2.cue\n', 'ps1/FF/FF.m3u')
for n in '12':
    f(f'FF{n}.cue', f'FILE "FF{n}.bin" BINARY\n'.encode(), f'ps1/FF/FF{n}.cue'); f(f'FF{n}.bin', one, f'ps1/FF/FF{n}.bin')
f('CD2.cue', b'FILE "CD2.bin" BINARY\n'); f('CD2.bin', iso(b'PLAYSTATION', True, b'BOOT2 = cdrom0'))
f('song.m3u', b'song.mp3\n'); f('notes.txt', b'x'); f('empty.zip', b''); f('empty.chd', b''); f('empty.pbp', b'')
pk = lambda t: b'\x7fPKG' + b'\0' * 0x2c + b'UP0000-' + t + b'00001_00' + b'\0' * 64
f('Gravity.pkg', pk(b'PCSA'), '../vista/Gravity.pkg'); f('Patapon.pkg', pk(b'NPUG')); f('Mac.pkg', b'xar!')
f('work.bin', b'\0' * 512, '../vista/work.bin'); f('workout.bin', b'\0' * 900); f('Same.vpk', b'PK\3\4x', '../vista/Same (2).vpk'); f('no.vpk', b'x')
gc = b'GALE01' + b'\0' * 22 + b'\xc2\x33\x9f\x3d' + b'\0' * 100; wii = b'RMCE01' + b'\0' * 18 + b'\x5d\x1c\x9e\xa3' + b'\0' * 100
rvz = lambda kind: b'RVZ\1' + b'\0' * 0x44 + struct.pack('>I', kind) + b'\0' * 60
f('Melee.iso', gc, 'gamecube/Melee.iso'); f('Kart.iso', wii, 'wii/Kart.iso'); f('Sunshine.rvz', rvz(1), 'gamecube/Sunshine.rvz'); f('Galaxy.rvz', rvz(2), 'wii/Galaxy.rvz'); f('Bad.rvz', rvz(7))
f('Small.ciso', b'CISO' + b'\0' * (0x8000 - 4) + gc, 'gamecube/Small.ciso'); f('Party.wbfs', b'WBFS' + b'\0' * 100, 'wii/Party.wbfs')
f('Channel.wad', b'\0\0\0\x20Is' + b'\0' * 100, 'wii/Channel.wad'); f('DOOM.wad', b'IWAD' + b'\0' * 100); f('World.wua', b'x', 'wiiu/World.wua')
f('Brawl.rvz.part0', rvz(2), 'wii/Brawl.rvz/Brawl.rvz.part0'); f('Brawl.rvz.part1', b'x', 'wii/Brawl.rvz/Brawl.rvz.part1'); f('Brawl.rvz.part2', b'x', 'wii/Brawl.rvz/Brawl.rvz.part2')
f('Two.wbfs', b'WBFS' + b'\0' * 100, 'wii/Two.wbfs'); f('Two.wbf1', b'x', 'wii/Two.wbf1')
def ncch(t): return b'\0' * 0x100 + b'NCCH' + b'\0' * 0x14 + struct.pack('<Q', t) + b'\0' * 0x200
def cci(t): return b'\0' * 0x100 + b'NCSD' + b'\0' * 0x1c + struct.pack('<II', 0x20, 8) + b'\0' * (0x4000 - 0x128) + ncch(t)
def cia(t): return (struct.pack('<IHHIII', 0x2020, 0, 0, 0xA00, 0x350, 0xB34) + b'\0' * 0x2010).ljust(0x2040 + 0xA00 + 0x380, b'\0') + b'\0\1\0\4' + b'\0' * (0x13C + 0x4C) + struct.pack('>Q', t) + b'\0' * 0xB00
D = 'Nintendo 3DS/'
f('Kart 7.3ds', cci(0x0004000000030800), D + 'Kart 7.3ds'); f('Program.cxi', ncch(0x0004000000030900), D + 'Program.cxi'); f('Land.CIA', cia(0x0004000000054000), D + 'Land.CIA')
f('Land update.cia', cia(0x0004000E00054000), D + 'Land update.cia'); f('Land DLC.cia', cia(0x0004008C00054000), D + 'Land DLC.cia'); f('System.cia', cia(0x0004001000021000)); f('model.3ds', b'MM' + b'\0' * 5000); f('short.cia', b'\x20\x20\0\0')
open(o + '/want.txt', 'w').write(''.join(f'{a}|{b}\n' for a, b in want.items()))
