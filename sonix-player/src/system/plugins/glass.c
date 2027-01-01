#include "glass.h"

#ifdef HOST_BUILD

// On the simulator the glass is a mouse in a window; LVGL keeps it.
bool glass_take(int width, int height, void (*on)(const screenlink_contact_t *at, int count)) {
	(void)width, (void)height, (void)on;
	return false;
}
void glass_give_back(void) {}
bool glass_taken(void) { return false; }

#else

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "src/system/core/panel.h"
#include "src/system/device/power.h"

#define FINGERS SCREENLINK_CONTACTS
#define LOOK_MS 100 // how often the thread sees that it is to stop

static pthread_t reader;
static bool live;
static volatile bool leaving, taken;
static void (*tell)(const screenlink_contact_t *at, int count);
static int glass_w, glass_h;
static struct {
	int low, high;
} range_x, range_y;

// cst8xx_touch.ko (the input device "hyn_ts") reports each finger on every other scan
// only, by a counter of its own. The input core drops the packets left empty, so one
// finger is fine; two out of step arrive one a packet, and each would be on the glass
// half the time. There a finger is kept by its id until it is missing from two packets
// in a row, or BTN_TOUCH says the glass is clear.
static bool every_other;

bool glass_taken(void) { return taken; }

// The way lv_evdev maps them: by the range of ABS_X/ABS_Y when the driver declares one,
// as points otherwise. Not by the multitouch axes: cst8xx_touch.ko declares 720 x 1280
// for a panel it reports in points of 480 x 800.
static void read_ranges(int fd) {
	struct input_absinfo info;
	range_x.low = range_y.low = 0;
	range_x.high = glass_w - 1;
	range_y.high = glass_h - 1;
	if (ioctl(fd, EVIOCGABS(ABS_X), &info) == 0 && info.maximum > info.minimum) {
		range_x.low = info.minimum;
		range_x.high = info.maximum;
	}
	if (ioctl(fd, EVIOCGABS(ABS_Y), &info) == 0 && info.maximum > info.minimum) {
		range_y.low = info.minimum;
		range_y.high = info.maximum;
	}
}

static int scaled(int value, int low, int high, int size) {
	if (high <= low)
		return 0;
	long long at = (long long)(value - low) * (size - 1) / (high - low);
	return at < 0 ? 0 : at > size - 1 ? size - 1 : (int)at;
}

// Turned with the screen, which LVGL's calibration does only for LVGL.
static screenlink_contact_t on_screen(int raw_x, int raw_y, int id) {
	int x = scaled(raw_x, range_x.low, range_x.high, glass_w), y = scaled(raw_y, range_y.low, range_y.high, glass_h);
	if (display_get_rotated()) {
		x = glass_w - 1 - x;
		y = glass_h - 1 - y;
	}
	return (screenlink_contact_t){(int16_t)x, (int16_t)y, (int16_t)id};
}

// Two protocols, as which one a driver speaks is not promised. A sends the fingers one
// after another, a SYN_MT_REPORT after each and SYN_REPORT after all; an empty packet
// means a clear glass, and gt9xx sends that one without any SYN_MT_REPORT at all. B
// numbers the places a finger may have (ABS_MT_SLOT), and an id of -1 empties one.
static void *read_fingers(void *arg) {
	int fd = (int)(intptr_t)arg;
	struct {
		int x, y, id, missed;
		bool on;
	} place[FINGERS], held[FINGERS];
	screenlink_contact_t now[FINGERS], before[FINGERS];
	memset(place, 0, sizeof(place));
	memset(held, 0, sizeof(held));
	int before_count = 0, slot = 0, count = 0;
	int x = -1, y = -1, id = -1;
	struct {
		int x, y, id;
	} packet[FINGERS];
	bool speaks_a = false, speaks_b = false, says_clear = false;

	while (!leaving) {
		struct pollfd on = {.fd = fd, .events = POLLIN};
		if (poll(&on, 1, LOOK_MS) <= 0)
			continue;
		struct input_event events[64];
		ssize_t got = read(fd, events, sizeof(events));
		if (got < (ssize_t)sizeof(events[0])) {
			if (got < 0 && (errno == EINTR || errno == EAGAIN))
				continue;
			break; // the node went away
		}
		for (int i = 0; i < (int)(got / (ssize_t)sizeof(events[0])); i++) {
			const struct input_event *e = &events[i];
			if (e->type == EV_ABS && e->code == ABS_MT_SLOT) {
				speaks_b = true;
				slot = e->value >= 0 && e->value < FINGERS ? e->value : 0;
			} else if (e->type == EV_ABS && e->code == ABS_MT_TRACKING_ID) {
				id = e->value;
				if (speaks_b)
					place[slot].on = e->value >= 0;
			} else if (e->type == EV_ABS && e->code == ABS_MT_POSITION_X) {
				x = e->value;
				if (speaks_b) {
					place[slot].x = x;
					place[slot].on = true;
				}
			} else if (e->type == EV_ABS && e->code == ABS_MT_POSITION_Y) {
				y = e->value;
				if (speaks_b) {
					place[slot].y = y;
					place[slot].on = true;
				}
			} else if (e->type == EV_KEY && e->code == BTN_TOUCH) {
				says_clear = e->value == 0;
			} else if (e->type == EV_SYN && e->code == SYN_MT_REPORT) {
				speaks_a = true;
				if (x >= 0 && y >= 0 && count < FINGERS) {
					packet[count].x = x;
					packet[count].y = y;
					packet[count++].id = id;
				}
				x = y = id = -1;
			} else if (e->type == EV_SYN && e->code == SYN_REPORT) {
				if (!speaks_a && !speaks_b)
					continue; // nothing to go by yet
				int n = 0;
				if (says_clear) {
					memset(held, 0, sizeof(held));
				} else if (speaks_b) {
					for (int s = 0; s < FINGERS; s++)
						if (place[s].on)
							now[n++] = on_screen(place[s].x, place[s].y, s);
				} else {
					for (int s = 0; s < FINGERS; s++)
						held[s].missed++;
					for (int s = 0; s < count; s++) {
						int of = packet[s].id;
						if (every_other && of >= 0 && of < FINGERS) {
							held[of].x = packet[s].x;
							held[of].y = packet[s].y;
							held[of].missed = 0;
							held[of].on = true;
						} else if (n < FINGERS)
							now[n++] = on_screen(packet[s].x, packet[s].y, of >= 0 ? of : s);
					}
					for (int s = 0; s < FINGERS && n < FINGERS; s++) {
						held[s].on = held[s].on && held[s].missed <= 1;
						if (held[s].on)
							now[n++] = on_screen(held[s].x, held[s].y, s);
					}
				}
				count = 0;
				if (speaks_a)
					x = y = id = -1;
				if (n != before_count || memcmp(now, before, (size_t)n * sizeof(now[0]))) {
					tell(now, n);
					memcpy(before, now, sizeof(before));
					before_count = n;
				}
			}
		}
	}
	close(fd);
	if (before_count)
		tell(NULL, 0);
	return NULL;
}

bool glass_take(int width, int height, void (*on)(const screenlink_contact_t *at, int count)) {
	if (live)
		return true;
	const char *node = panel_touch_device();
	int fd = node ? open(node, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
	if (fd < 0) {
		fprintf(stderr, "glass: %s does not open: %s\n", node ? node : "the touch panel", node ? strerror(errno) : "there is none");
		return false;
	}
	glass_w = width;
	glass_h = height;
	tell = on;
	read_ranges(fd);
	char name[64] = "";
	if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) < 0)
		name[0] = '\0';
	every_other = !strcmp(name, "hyn_ts");
	// LVGL lets go first: the other way round both read the first touch, and it would
	// press whatever is underneath as well.
	panel_touch_enable(false);
	leaving = false;
	if (pthread_create(&reader, NULL, read_fingers, (void *)(intptr_t)fd)) {
		panel_touch_enable(true);
		close(fd);
		return false;
	}
	live = taken = true;
	return true;
}

void glass_give_back(void) {
	if (!live)
		return;
	leaving = true;
	pthread_join(reader, NULL);
	live = taken = false;
	panel_touch_enable(true);
}

#endif
