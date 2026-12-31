// Prisma HOME off and on, from outside the console's system (5.5). GPL-2.0.
//
// Atmosphere always takes the HOME menu it finds in
// atmosphere/contents/0100000000001000/exefs.nsp: no key and no Hekate entry
// skips it. So it has to have another name before the system starts. The names
// are the ones the daemon's guard and OmniLaunch-Manager use.
// Only FatFs here: tools/rescue_test runs this very file on FAT32 and exFAT cards.
#include <string.h>
#include <libs/fatfs/ff.h>
#include "toggle.h"

#define HOME_DIR "atmosphere/contents/0100000000001000/"
#define HOME_ON  HOME_DIR "exefs.nsp"
#define HOME_OFF HOME_DIR "exefs.nsp.disabled"
// The panels, only with the mark the menu leaves: another program's are not ours.
#define OVL_DIR  "atmosphere/contents/010000000000100C/"
#define OVL_MARK OVL_DIR "prisma.txt"
#define OVL_ON   OVL_DIR "exefs"
#define OVL_OFF  OVL_DIR "exefs.prisma-off"

// 1: there; 0: not there; -1: the card does not say.
static int there(const char *path)
{
	FRESULT r = f_stat(path, NULL);
	if (r == FR_OK)
		return 1;
	return (r == FR_NO_FILE || r == FR_NO_PATH) ? 0 : -1;
}

static int gone(const char *path)
{
	FRESULT r = f_unlink(path);
	return r == FR_OK || r == FR_NO_FILE || r == FR_NO_PATH;
}

static int renamed(const char *from, const char *to)
{
	return f_rename(from, to) == FR_OK && there(from) == 0 && there(to) == 1;
}

enum prisma_result prisma_off(void)
{
	enum prisma_result r = PRISMA_ALREADY;

	int on = there(HOME_ON);
	if (on < 0)
		return PRISMA_CARD;
	if (on)
	{
		// An older copy left there from another time: the one in use takes its place.
		if (!gone(HOME_OFF) || !renamed(HOME_ON, HOME_OFF))
			return PRISMA_CARD;
		r = PRISMA_DONE;
	}

	int mark = there(OVL_MARK), panels = there(OVL_ON);
	if (mark < 0 || panels < 0)
		return PRISMA_CARD;
	if (mark && panels)
	{
		if (!gone(OVL_OFF "/main") || !gone(OVL_OFF "/main.npdm") || !gone(OVL_OFF) || !renamed(OVL_ON, OVL_OFF))
			return PRISMA_CARD;
		r = PRISMA_DONE;
	}
	return r;
}

enum prisma_result prisma_on(void)
{
	enum prisma_result r = PRISMA_ALREADY;

	int on = there(HOME_ON), off = there(HOME_OFF);
	if (on < 0 || off < 0)
		return PRISMA_CARD;
	if (!on && !off)
		return PRISMA_NOT_THERE;

	// The panels first: HOME is the one that says it is on. One that is already
	// in its place (a ZIP copied by hand) is the newer.
	int mark = there(OVL_MARK), panels = there(OVL_ON), waiting = there(OVL_OFF);
	if (mark < 0 || panels < 0 || waiting < 0)
		return PRISMA_CARD;
	if (mark && waiting && !panels)
	{
		if (!renamed(OVL_OFF, OVL_ON))
			return PRISMA_CARD;
		r = PRISMA_DONE;
	}
	if (!on)
	{
		if (!renamed(HOME_OFF, HOME_ON))
			return PRISMA_CARD;
		r = PRISMA_DONE;
	}
	return r;
}

// For the report. Never a reason to stop.
void prisma_log(const char *what, enum prisma_result r)
{
	static const char *const names[] = { "done", "already", "not there", "card error" };
	FIL f;
	UINT n;
	if (f_open(&f, "config/OmniLaunch/hekate_log.txt", FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
		return;
	if (f_size(&f) < 4096)
		f_lseek(&f, f_size(&f));
	else
		f_truncate(&f);
	f_write(&f, what, strlen(what), &n);
	f_write(&f, ": ", 2, &n);
	f_write(&f, names[r], strlen(names[r]), &n);
	f_write(&f, "\n", 1, &n);
	f_close(&f);
}
