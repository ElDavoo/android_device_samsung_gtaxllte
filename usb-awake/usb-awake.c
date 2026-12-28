/*
 * SPDX-FileCopyrightText: 2026 Davide Palma
 * SPDX-License-Identifier: Apache-2.0
 *
 * Keeps the tablet awake while a computer uses it over USB.
 *
 * In suspend the USB controller stops answering, and the computer drops the
 * connection: with the screen off adb and file transfers broke off every few
 * seconds. With a charger, or a computer that sleeps itself, nothing is held.
 */
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <unistd.h>

#define STATE "/sys/class/udc/13600000.usb/state"
#define POWER "/sys/class/power_supply/sm5703-charger/online"
#define NAME "usb-awake"

static int starts_with(int fd, const char *what)
{
	char s[32] = "";

	return pread(fd, s, sizeof(s) - 1, 0) > 0 && !strncmp(s, what, strlen(what));
}

static int tell(const char *file)
{
	int fd = open(file, O_WRONLY | O_CLOEXEC), ok;

	if (fd < 0)
		return 0;
	ok = write(fd, NAME, strlen(NAME)) > 0;
	close(fd);
	return ok;
}

int main(void)
{
	int state = open(STATE, O_RDONLY | O_CLOEXEC), power = open(POWER, O_RDONLY | O_CLOEXEC);
	int held = 0;

	if (state < 0 || power < 0)
		return 1;
	/* after a crash the old one may still be there */
	tell("/sys/power/wake_unlock");
	for (;;) {
		struct pollfd p = { .fd = state, .events = POLLPRI };
		/* reading also arms poll() again */
		int used = starts_with(state, "configured"), want = used && starts_with(power, "1");

		if (want != held && tell(want ? "/sys/power/wake_lock" : "/sys/power/wake_unlock"))
			held = want;
		/* The controller may miss that the cable is gone, the charger does not */
		poll(&p, 1, used ? 5000 : -1);
	}
}
