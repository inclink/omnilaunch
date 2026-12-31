// The program Hekate opens before the system, to start without Prisma HOME or to
// put it back (5.5). Built twice, with PRISMA_ON 0 and 1.
//
// Starting up, and opening another program, are Hekate's own (bootloader/main.c,
// GPL-2.0, Copyright (c) 2018 naehrwert, (c) 2018-2026 CTCaer).
// When it ends it opens Hekate again, as if the console had just been turned on:
// Hekate then starts whatever it always starts. After an error, its menu.
#include <string.h>
#include <stdlib.h>
#include <bdk.h>
#include <libs/fatfs/ff.h>
#include "toggle.h"

boot_cfg_t __attribute__((section ("._boot_cfg"))) b_cfg;
const volatile ipl_ver_meta_t __attribute__((section ("._ipl_version"))) ipl_ver = {
	.magic             = 0x4D535250, // "PRSM": never taken for a Hekate
	.version           = 0,
	.rcfg.rsvd_flags   = 0,
	.rcfg.bclk_t210    = BPMP_CLK_LOWER_BOOST,
	.rcfg.bclk_t210b01 = BPMP_CLK_DEFAULT_BOOST
};
volatile nyx_storage_t *nyx_str = (nyx_storage_t *)NYX_STORAGE_ADDR;

extern void pivot_stack(u32 stack_top);

#define HEKATE_MAGIC        0x43544349 // "ICTC"
#define RELOC_META_OFF      0x7C
#define PATCHED_RELOC_SZ    0x94
#define PATCHED_RELOC_STACK 0x40007000
#define PATCHED_RELOC_ENTRY 0x40010000
#define EXT_PAYLOAD_ADDR    0xC0000000
#define RCM_PAYLOAD_ADDR    (EXT_PAYLOAD_ADDR + ALIGN(PATCHED_RELOC_SZ, 0x10))

// The panel stands on its side: the text is written on a page of 1280 x 720 and
// turned as it is copied. No accents: the letters are Hekate's.
#define PAGE_W 1280
#define PAGE_H 720
static u32 *screen, *page;

static void line(u32 y, u32 color, const char *text)
{
	gfx_con_setpos((PAGE_W - strlen(text) * 16) / 2, y);
	gfx_con_setcol(color, 0, 0);
	gfx_con.mute = false;
	gfx_puts(text);
	gfx_con.mute = true;
}

static void say(u32 color, const char *es, const char *en, bool button)
{
	memset(page, 0, PAGE_W * PAGE_H * sizeof(u32));
	line(270, 0xFFFFFFFF, "Prisma HOME");
	line(330, color, es);
	line(360, 0xFFA0A0A0, en);
	if (button)
		line(420, 0xFFFFFFFF, "Presione un boton para apagar / Press a button to turn off");
	for (u32 y = 0; y < PAGE_H; y++)
		for (u32 x = 0; x < PAGE_W; x++)
			screen[(PAGE_W - 1 - x) * PAGE_H + y] = page[y * PAGE_W + x];
	bpmp_mmu_maintenance(BPMP_MMU_MAINT_CLN_INV_WAY, false); // what is still in the cache is not on the screen
}

// Only comes back when it could not.
static void open_hekate(bool menu)
{
	static const char *const places[] = { "bootloader/update.bin", "payload.bin" };
	u32 size = 0;
	u8 *buf = NULL;

	for (u32 i = 0; i < ARRAY_SIZE(places) && !buf; i++)
	{
		buf = sd_file_read(places[i], &size);
		if (!buf)
			continue;
		ipl_ver_meta_t *ver = (ipl_ver_meta_t *)(buf + PATCHED_RELOC_SZ + sizeof(boot_cfg_t));
		if (size < 0x200 || size > 0x30000 || ver->magic != HEKATE_MAGIC)
		{
			free(buf);
			buf = NULL;
		}
	}
	if (!buf)
		return;

	boot_cfg_t *cfg = (boot_cfg_t *)(buf + PATCHED_RELOC_SZ);
	memset(cfg, 0, sizeof(boot_cfg_t));
	if (menu)
		cfg->boot_cfg = BOOT_CFG_AUTOBOOT_EN; // with autoboot 0: stay in the menu

	sd_end();

	memcpy((void *)RCM_PAYLOAD_ADDR, buf, size);
	memcpy((void *)EXT_PAYLOAD_ADDR, (void *)IPL_LOAD_ADDR, PATCHED_RELOC_SZ);
	volatile reloc_meta_t *relocator = (reloc_meta_t *)(EXT_PAYLOAD_ADDR + RELOC_META_OFF);
	relocator->start = PATCHED_RELOC_ENTRY - ALIGN(PATCHED_RELOC_SZ, 0x10);
	relocator->stack = PATCHED_RELOC_STACK;
	relocator->end   = PATCHED_RELOC_ENTRY + ALIGN(size, 0x10);
	relocator->ep    = PATCHED_RELOC_ENTRY;

	hw_deinit(false);

	void (*go)() = (void *)EXT_PAYLOAD_ADDR;
	(*go)();
}

static void end(const char *es, const char *en)
{
	say(0xFFFFCC00, es, en, true);
	msleep(1000);
	btn_wait();
	power_set_state(POWER_OFF_RESET);
	while (true)
		bpmp_halt();
}

void ipl_main()
{
	hw_init();
	pivot_stack(IPL_LOAD_ADDR);
	heap_init((void *)IPL_HEAP_START);
	max77620_rtc_prep_read();
	display_init();
	bpmp_clk_rate_set(hw_get_chip_id() == GP_HIDREV_MAJOR_T210B01 ? ipl_ver.rcfg.bclk_t210b01 : ipl_ver.rcfg.bclk_t210);

	gfx_con.mute = true; // what the card says of itself has no page to be written on yet
	bool no_card = sd_mount();

	screen = display_init_window_a_pitch();
	page = (u32 *)malloc(PAGE_W * PAGE_H * sizeof(u32));
	gfx_init_ctxt(page, PAGE_W, PAGE_H, PAGE_W);
	gfx_con_init();
	gfx_con.mute = true;
	display_backlight_pwm_init();
	display_backlight_brightness(100, 1000);

	if (no_card)
		end("No se pudo leer la micro SD. No se cambio nada.", "The micro SD could not be read. Nothing was changed.");

#if PRISMA_ON
	enum prisma_result r = prisma_on();
	prisma_log("on", r);
	const char *es = "Prisma HOME activado. Iniciando...", *en = "Prisma HOME is on. Starting...";
#else
	enum prisma_result r = prisma_off();
	prisma_log("off", r);
	const char *es = "Prisma HOME desactivado. Iniciando...", *en = "Prisma HOME is off. Starting...";
#endif

	// It was already so: nobody needs this twice in a row, unless Hekate opens it by
	// itself (Auto Boot) and it would go round for ever (5.5.2). Hekate's menu, then.
	bool again = r == PRISMA_ALREADY;
	if (again)
	{
#if PRISMA_ON
		es = "Prisma HOME ya estaba activado. Abriendo el menu de Hekate...";
		en = "Prisma HOME was already on. Opening Hekate's menu...";
#else
		es = "Prisma HOME ya estaba desactivado. Abriendo el menu de Hekate...";
		en = "Prisma HOME was already off. Opening Hekate's menu...";
#endif
	}
	bool bad = r == PRISMA_NOT_THERE || r == PRISMA_CARD;
	if (r == PRISMA_NOT_THERE)
		say(0xFFFFCC00, "Prisma HOME no esta en la micro SD. Copie otra vez su ZIP.", "Prisma HOME is not on the micro SD. Copy its ZIP again.", false);
	else if (bad)
		say(0xFFFFCC00, "No se pudo escribir en la micro SD.", "The micro SD could not be written.", false);
	else
		say(0xFF96FF00, es, en, false);

	msleep(bad ? 8000 : again ? 3000 : 1500);
	open_hekate(bad || again);
	end("No se encontro Hekate (bootloader/update.bin).", "Hekate was not found (bootloader/update.bin).");
}
