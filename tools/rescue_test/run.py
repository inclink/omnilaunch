# The built programs themselves, in an emulator of the ARM7: from where Hekate leaves
# them until they jump into Hekate again. The hardware is answered here; the start,
# the text and the jump are the real code.   run.py <folder of build> <out>
import os, struct, subprocess, sys
from unicorn import *
from unicorn.arm_const import *
build, out = sys.argv[1], sys.argv[2]
bad = 0
def ok(c, what):
    global bad
    if not c: print('!!', what); bad = 1
hekate = bytearray(os.urandom(0x1F000)); hekate[0x94:0x118] = bytes(0x84); hekate[0x118:0x11C] = b'ICTC'
def run(on, result, card=True, have=True):
    d = f'{build}/prisma{on}'
    rows = [l.split() for l in subprocess.check_output(['arm-none-eabi-nm', d + '/prisma.elf'], text=True).splitlines()]
    names = {r[2]: int(r[0], 16) for r in rows if len(r) == 3}
    code = open(d + '/prisma.bin', 'rb').read()
    u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.mem_map(0x40000000, 0x40000); u.mem_map(0x80000000, 0x30000000); u.mem_map(0xC0000000, 0x200000)
    u.mem_map(0x60000000, 0x100000); u.mem_map(0x70000000, 0x100000) # the registers: written, not answered
    u.mem_write(0x40010000, code) # PATCHED_RELOC_ENTRY: where Hekate leaves a program
    log, st = [], {'sp': 0x40008000, 'end': None, 'left': False}
    shows = 0xA0000000
    def ret(v=0):
        lr = u.reg_read(UC_ARM_REG_LR); u.reg_write(UC_ARM_REG_R0, v & 0xffffffff)
        cpsr = u.reg_read(UC_ARM_REG_CPSR); u.reg_write(UC_ARM_REG_CPSR, cpsr | 0x20 if lr & 1 else cpsr & ~0x20); u.reg_write(UC_ARM_REG_PC, lr)
    def text(p):
        s = b''
        while (c := bytes(u.mem_read(p, 1))) != b'\0': s += c; p += 1
        return s.decode()
    def read_file():
        p = text(u.reg_read(UC_ARM_REG_R0)); log.append('read ' + p)
        if not have or p != 'bootloader/update.bin': return 0
        u.mem_write(0x90000000, bytes(hekate)); u.mem_write(u.reg_read(UC_ARM_REG_R1), struct.pack('<I', len(hekate))); return 0x90000000
    answers = {'hw_init': 0, 'max77620_rtc_prep_read': 0, 'display_init': 0, 'bpmp_clk_rate_set': 0, 'hw_get_chip_id': 0, 'display_backlight_pwm_init': 0,
               'display_backlight_brightness': 0, 'sd_mount': 0 if card else 1, 'display_init_window_a_pitch': shows, 'prisma_off': result, 'prisma_on': result,
               'prisma_log': 0, 'sd_file_read': read_file, 'sd_end': 0, 'msleep': 0, 'hw_deinit': 0, 'btn_wait': 0, 'bpmp_mmu_maintenance': 0, 'power_set_state': 'stop', 'free': 0}
    at = {names[n] & ~1: (n, a) for n, a in answers.items() if n in names}
    def step(u, pc, size, _):
        sp = u.reg_read(UC_ARM_REG_SP)
        if log and not st['left'] and sp <= 0x40008000: st['sp'] = min(st['sp'], sp)
        if pc == 0x40010000 and st['left']: st['end'] = 'hekate'; u.emu_stop(); return
        if pc in at:
            n, a = at[pc]; log.append(n)
            if n == 'hw_deinit': st['left'] = True
            if a == 'stop': st['end'] = 'off'; u.emu_stop(); return
            ret(a() if callable(a) else a)
    u.hook_add(UC_HOOK_BLOCK, step)
    try: u.emu_start(0x40010000, 0, count=400_000_000)
    except UcError as e: ok(False, f'{e} pc={u.reg_read(UC_ARM_REG_PC):x} {log}'); return log, st, None, None
    return log, st, bytes(u.mem_read(0x40010000, len(hekate))), bytes(u.mem_read(shows, 720 * 1280 * 4))
def picture(fb, name):
    from PIL import Image
    if fb: Image.frombytes('RGBA', (720, 1280), fb, 'raw', 'BGRA').convert('RGB').transpose(Image.ROTATE_270).save(f'{out}/{name}.png')
for on in (0, 1):
    me = 'prisma_on' if on else 'prisma_off'; other = 'prisma_off' if on else 'prisma_on'
    for result, menu in ((0, 0), (1, 0), (2, 1), (3, 1)):
        log, st, there, fb = run(on, result)
        want = bytearray(hekate); want[0x94] = menu
        ok(st['end'] == 'hekate' and there == bytes(want), f'{me} {result}: Hekate whole, menu={menu} ({st["end"]}) {log}')
        ok(me in log and other not in log, 'the right one')
        ok('sd_end' in log and 'hw_deinit' in log and log.index('sd_end') < log.index('hw_deinit'), 'card closed first')
        ok(st['sp'] > 0x40008000 - 0x1000, f"stack {st['sp']:x}")
        picture(fb, f'{me}-{result}')
log, st, _, fb = run(0, 0, card=False); ok(st['end'] == 'off' and 'prisma_off' not in log, 'no card'); picture(fb, 'no-card')
log, st, _, fb = run(0, 0, have=False); ok(st['end'] == 'off' and 'read payload.bin' in log, 'no Hekate'); picture(fb, 'no-hekate')
print('programs:', 'FAILED' if bad else 'ok'); sys.exit(bad)
