// Prisma HOME off and on, from outside the console's system (5.5). GPL-2.0.
#ifndef PRISMA_TOGGLE_H
#define PRISMA_TOGGLE_H

enum prisma_result {
	PRISMA_DONE = 0,    // changed as asked
	PRISMA_ALREADY,     // it was already that way
	PRISMA_NOT_THERE,   // asked to be on, and it is not on the card
	PRISMA_CARD,        // the card could not be written
};

// Renames only; Atmosphere reads those two names as it starts.
enum prisma_result prisma_off(void);
enum prisma_result prisma_on(void);
void prisma_log(const char *what, enum prisma_result r);

#endif
