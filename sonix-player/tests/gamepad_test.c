// Gamepads as the kernel's generic driver shows them: every maker's own order of buttons
// has to come out as the same places, and nothing may be held before the pad has said so.
// cc -O2 -std=gnu11 -Wall -Wextra -Werror -I. tests/gamepad_test.c
// src/system/core/config.c -pthread -o /tmp/gamepad-test
#include <stdarg.h>
#include <sys/ioctl.h>
static int fake_ioctl(int fd, unsigned long what, ...);
#define ioctl fake_ioctl
#include "src/system/input/gamepad.c"
#undef ioctl

#include <assert.h>

static struct {
	int bus, vendor, product;
	const char *name;
	unsigned long keys[WORDS(KEY_CNT)], axes[WORDS(ABS_CNT)], down[WORDS(KEY_CNT)];
	int least[ABS_CNT], most[ABS_CNT], now[ABS_CNT];
} dev;

static int fake_ioctl(int fd, unsigned long what, ...) {
	(void)fd;
	va_list list;
	va_start(list, what);
	void *to = va_arg(list, void *);
	va_end(list);
	const unsigned nr = _IOC_NR(what);
	const size_t size = _IOC_SIZE(what);
#define GIVE(from) (memcpy(to, from, size < sizeof(from) ? size : sizeof(from)), 1)
	if (nr == _IOC_NR(EVIOCGID)) {
		*(struct input_id *)to = (struct input_id){(uint16_t)dev.bus, (uint16_t)dev.vendor, (uint16_t)dev.product, 0};
		return 0;
	}
	if (nr == _IOC_NR(EVIOCGNAME(0)))
		return snprintf(to, size, "%s", dev.name);
	if (nr == _IOC_NR(EVIOCGKEY(0)))
		return GIVE(dev.down);
	if (nr == _IOC_NR(EVIOCGBIT(EV_KEY, 0)))
		return GIVE(dev.keys);
	if (nr == _IOC_NR(EVIOCGBIT(EV_ABS, 0)))
		return GIVE(dev.axes);
	if (nr >= _IOC_NR(EVIOCGABS(0)) && nr < _IOC_NR(EVIOCGABS(0)) + ABS_CNT) {
		int i = (int)(nr - _IOC_NR(EVIOCGABS(0)));
		*(struct input_absinfo *)to = (struct input_absinfo){.value = dev.now[i], .minimum = dev.least[i], .maximum = dev.most[i]};
		return 0;
	}
	assert(!"an ioctl the test does not know");
	return -1;
}

static void set(unsigned long *of, int which) { of[(unsigned)which / BITS] |= 1ul << ((unsigned)which % BITS); }
static void axis(int which, int least, int most) {
	set(dev.axes, which);
	dev.least[which] = least;
	dev.most[which] = most;
}

static int to_pad;
static pthread_t thread;
static uint32_t heard;
static int heard_pads = -1, heard_times;
static pthread_mutex_t ear = PTHREAD_MUTEX_INITIALIZER;

static void hear(uint32_t held, int pads) {
	pthread_mutex_lock(&ear);
	heard = held;
	heard_pads = pads;
	heard_times++;
	pthread_mutex_unlock(&ear);
}

static void *reading(void *fd) {
	gamepad_read((int)(intptr_t)fd, "/dev/input/test");
	close((int)(intptr_t)fd);
	return NULL;
}

// The kernel's own way with a list of `count` buttons, the first one at `first`.
static void begin(int bus, int vendor, int product, const char *name, int first, int count) {
	memset(&dev, 0, sizeof(dev));
	dev.bus = bus, dev.vendor = vendor, dev.product = product, dev.name = name;
	for (int i = 0; i < count; i++)
		set(dev.keys, first + i);
	axis(ABS_X, 0, 255);
	axis(ABS_Y, 0, 255);
	axis(ABS_HAT0X, -1, 1);
	axis(ABS_HAT0Y, -1, 1);
}

static void wait_for(uint32_t held, int pads) {
	for (int i = 0; i < 2000; i++) {
		pthread_mutex_lock(&ear);
		bool well = heard == held && heard_pads == pads;
		pthread_mutex_unlock(&ear);
		if (well) {
			assert(gamepad_held() == held && gamepad_count() == pads);
			return;
		}
		usleep(1000);
	}
	fprintf(stderr, "%s: %#x of %d pads, wanted %#x of %d\n", dev.name, heard, heard_pads, held, pads);
	abort();
}

static void plug(void) {
	int fds[2];
	assert(gamepad_is(0));
	assert(!pipe(fds));
	to_pad = fds[1];
	assert(!pthread_create(&thread, NULL, reading, (void *)(intptr_t)fds[0]));
	wait_for(0, 1); // nothing is held, whatever the axes say of themselves
}

static void unplug(void) {
	close(to_pad);
	pthread_join(thread, NULL);
	wait_for(0, 0);
}

static void put(int type, int code, int value) {
	struct input_event event[2] = {{.type = (uint16_t)type, .code = (uint16_t)code, .value = value}, {.type = EV_SYN, .code = SYN_REPORT}};
	assert(write(to_pad, event, sizeof(event)) == sizeof(event));
}

// Each of the buttons said by its number, in the order SOUTH EAST WEST NORTH L R SELECT START HOME; -1: none.
static void presses(int first, const int number[9], bool nintendo) {
	static const uint32_t PLACE[9] = {SCREENLINK_PAD_SOUTH, SCREENLINK_PAD_EAST, SCREENLINK_PAD_WEST, SCREENLINK_PAD_NORTH, SCREENLINK_PAD_L, SCREENLINK_PAD_R, SCREENLINK_PAD_SELECT, SCREENLINK_PAD_START, SCREENLINK_PAD_HOME};
	for (int i = 0; i < 9; i++) {
		if (number[i] < 0)
			continue;
		const uint32_t says = i == (nintendo ? 1 : 0) ? SCREENLINK_PAD_YES : i == (nintendo ? 0 : 1) ? SCREENLINK_PAD_NO : 0;
		put(EV_KEY, first + number[i], 1);
		wait_for(PLACE[i] | says, 1);
		put(EV_KEY, first + number[i], 0);
		wait_for(0, 1);
	}
}

static void ways(void) {
	put(EV_ABS, ABS_HAT0X, -1), wait_for(SCREENLINK_PAD_LEFT, 1);
	put(EV_ABS, ABS_HAT0Y, 1), wait_for(SCREENLINK_PAD_LEFT | SCREENLINK_PAD_DOWN, 1);
	put(EV_ABS, ABS_HAT0X, 1), wait_for(SCREENLINK_PAD_RIGHT | SCREENLINK_PAD_DOWN, 1);
	put(EV_ABS, ABS_HAT0X, 0), put(EV_ABS, ABS_HAT0Y, -1), wait_for(SCREENLINK_PAD_UP, 1);
	put(EV_ABS, ABS_HAT0Y, 0), wait_for(0, 1);
	put(EV_ABS, ABS_X, 127), put(EV_ABS, ABS_Y, 128); // at rest
	put(EV_ABS, ABS_X, 0), wait_for(SCREENLINK_PAD_LEFT, 1);
	put(EV_ABS, ABS_Y, 20), wait_for(SCREENLINK_PAD_LEFT | SCREENLINK_PAD_UP, 1);
	put(EV_ABS, ABS_X, 70), wait_for(SCREENLINK_PAD_LEFT | SCREENLINK_PAD_UP, 1); // not yet let go
	put(EV_ABS, ABS_X, 100), wait_for(SCREENLINK_PAD_UP, 1);
	put(EV_ABS, ABS_Y, 128), wait_for(0, 1);
	put(EV_ABS, ABS_X, 0), put(EV_ABS, ABS_HAT0X, 1); // the stick to one side, the cross to the other
	wait_for(0, 1);
	put(EV_ABS, ABS_X, 128), wait_for(SCREENLINK_PAD_RIGHT, 1);
	put(EV_ABS, ABS_HAT0X, 0), wait_for(0, 1);
}

int main(void) {
	char dir[] = "/tmp/gamepad-XXXXXX", path[64];
	assert(mkdtemp(dir));
	snprintf(path, sizeof(path), "%s/config.ini", dir);
	config_init(path);
	hear(0, 0);
	gamepad_listen(hear);

	static const struct {
		int vendor, product, count;
		const char *name;
		int number[9];
		bool nintendo;
	} PAD[] = { // the numbers are those of SDL's and RetroArch's lists
		{0x054c, 0x05c4, 14, "Wireless Controller", {1, 2, 0, 3, 4, 5, 8, 9, 12}, false},
		{0x054c, 0x0ce6, 15, "DualSense Wireless Controller", {1, 2, 0, 3, 4, 5, 8, 9, 12}, false},
		{0x045e, 0x02e0, 11, "Xbox Wireless Controller", {0, 1, 2, 3, 4, 5, 6, 7, 10}, false},
		{0x045e, 0x0b13, 15, "Xbox Wireless Controller", {0, 1, 3, 4, 6, 7, 10, 11, 12}, false},
		{0x057e, 0x2009, 16, "Pro Controller", {0, 1, 2, 3, 4, 5, 8, 9, 12}, true},
		{0x2dc8, 0x6101, 16, "8BitDo SN30 Pro", {1, 0, 4, 3, 6, 7, 10, 11, 12}, true},
		{0x2dc8, 0x3230, 16, "8BitDo Zero 2 gamepad", {1, 0, 4, 3, 6, 7, 10, 11, -1}, true},
		{0x2dc8, 0x6012, 16, "8BitDo Ultimate 2 Wireless", {0, 1, 3, 4, 6, 7, 10, 11, 12}, false},
		{0x20bc, 0x5500, 16, "BETOP AX1 BFM", {0, 1, 3, 4, 6, 7, 10, 11, 12}, false},
		{0x1949, 0x0402, 15, "ipega media gamepad controller", {0, 1, 3, 4, 6, 7, 10, 11, 12}, false},
		{0x04e8, 0x7021, 12, "MOCUTE-053X", {0, 1, 2, 3, 4, 5, 8, 9, -1}, false},
	};
	for (size_t i = 0; i < sizeof(PAD) / sizeof(PAD[0]); i++) {
		begin(BUS_BLUETOOTH, PAD[i].vendor, PAD[i].product, PAD[i].name, BTN_SOUTH, PAD[i].count);
		plug();
		char name[64];
		assert(gamepad_name(name, sizeof(name)) && !strcmp(name, PAD[i].name));
		presses(BTN_SOUTH, PAD[i].number, PAD[i].nintendo);
		ways();
		unplug();
	}

	begin(BUS_USB, 0x0e8f, 0x0008, "GASIA CORP. PS(R) Gamepad", BTN_JOYSTICK, 13); // says it is a joystick
	plug();
	presses(BTN_JOYSTICK, (int[9]){2, 1, 3, 0, 4, 5, 8, 9, 12}, false);
	put(EV_KEY, BTN_JOYSTICK + 6, 1), wait_for(SCREENLINK_PAD_L2, 1);
	unplug(); // with a button held: it is not held any more

	// Triggers: at rest they are at one end, and that is not pulled.
	begin(BUS_BLUETOOTH, 0x045e, 0x02e0, "Xbox Wireless Controller", BTN_SOUTH, 11);
	axis(ABS_Z, 0, 1023), axis(ABS_RZ, 0, 1023);
	plug();
	put(EV_ABS, ABS_Z, 5), put(EV_ABS, ABS_RZ, 1000), wait_for(SCREENLINK_PAD_R2, 1);
	put(EV_ABS, ABS_RZ, 0), wait_for(0, 1);
	unplug();
	begin(BUS_BLUETOOTH, 0x054c, 0x05c4, "Wireless Controller", BTN_SOUTH, 14); // the right stick here
	axis(ABS_Z, 0, 255), axis(ABS_RZ, 0, 255);
	plug();
	put(EV_ABS, ABS_Z, 255), put(EV_KEY, BTN_SOUTH + 6, 1), wait_for(SCREENLINK_PAD_L2, 1);
	unplug();

	// The keys a pad has among those of a keyboard, and the menu without a Home.
	begin(BUS_BLUETOOTH, 0x045e, 0x02fd, "Xbox Wireless Controller", BTN_SOUTH, 15);
	set(dev.keys, KEY_BACK), set(dev.keys, KEY_HOMEPAGE), set(dev.keys, KEY_PLAYPAUSE);
	plug();
	put(EV_KEY, KEY_HOMEPAGE, 1), wait_for(SCREENLINK_PAD_HOME, 1), put(EV_KEY, KEY_HOMEPAGE, 0), wait_for(0, 1);
	put(EV_KEY, KEY_BACK, 1), wait_for(SCREENLINK_PAD_SELECT, 1);
	put(EV_KEY, BTN_START, 1), wait_for(SCREENLINK_PAD_SELECT | SCREENLINK_PAD_START | SCREENLINK_PAD_HOME, 1);
	unplug();

	// More was said than was listened to: what is held is asked.
	begin(BUS_BLUETOOTH, 0x045e, 0x0b13, "Xbox Wireless Controller", BTN_SOUTH, 15);
	plug();
	put(EV_KEY, BTN_SOUTH, 1), wait_for(SCREENLINK_PAD_SOUTH | SCREENLINK_PAD_YES, 1);
	set(dev.down, BTN_START);
	dev.now[ABS_X] = 128, dev.now[ABS_Y] = 128, dev.now[ABS_HAT0X] = 1;
	put(EV_SYN, SYN_DROPPED, 0), wait_for(SCREENLINK_PAD_START | SCREENLINK_PAD_RIGHT, 1);
	unplug();

	// Shown by hand, kept by the model, forgotten again.
	begin(BUS_BLUETOOTH, 0x1234, 0x5678, "Strange", BTN_SOUTH, 16);
	plug();
	assert(!gamepad_kept());
	gamepad_learn(true);
	static const uint8_t ORDER[] = {EAST, SOUTH, WEST, NORTH, L, R, SELECT, START};
	int of[GAMEPAD_BUTTONS] = {0};
	for (size_t i = 0; i < sizeof(ORDER); i++) { // the other way round
		put(EV_KEY, BTN_SOUTH + 15 - (int)i, 1);
		for (int k = 0; k < 2000 && !(of[ORDER[i]] = gamepad_learned()); k++)
			usleep(1000);
		assert(of[ORDER[i]] == BTN_SOUTH + 15 - (int)i && !gamepad_learned() && !gamepad_held());
		put(EV_KEY, BTN_SOUTH + 15 - (int)i, 0);
	}
	put(EV_ABS, ABS_HAT0Y, -1);
	while (!(of[UP] = gamepad_learned()))
		usleep(1000);
	assert(of[UP] == (AXIS_LOW | ABS_HAT0Y));
	put(EV_ABS, ABS_HAT0Y, 0);
	usleep(20000);
	assert(!gamepad_learned());
	gamepad_learn(false);
	gamepad_keep(of);
	assert(gamepad_kept());
	presses(BTN_SOUTH, (int[9]){14, 15, 13, 12, 11, 10, 9, 8, -1}, false);
	put(EV_KEY, BTN_SOUTH, 1), put(EV_ABS, ABS_HAT0Y, -1), wait_for(SCREENLINK_PAD_UP, 1); // the first one is nothing now
	put(EV_KEY, BTN_SOUTH, 0), put(EV_ABS, ABS_HAT0Y, 0), wait_for(0, 1);
	unplug();
	config_init(path); // the next day
	plug();
	assert(gamepad_kept());
	presses(BTN_SOUTH, (int[9]){14, 15, 13, 12, 11, 10, 9, 8, -1}, false);
	gamepad_forget();
	assert(!gamepad_kept());
	presses(BTN_SOUTH, (int[9]){0, 1, 3, 4, 6, 7, 10, 11, 12}, false);
	unplug();

	// What is not one: headphones' remote, a mouse, a keyboard, the panel.
	begin(BUS_BLUETOOTH, 1, 1, "WH-1000XM4 (AVRCP)", KEY_PLAYPAUSE, 1);
	assert(!gamepad_is(0));
	begin(BUS_BLUETOOTH, 1, 1, "Mouse", BTN_LEFT, 5);
	assert(!gamepad_is(0));
	begin(BUS_BLUETOOTH, 1, 1, "Keyboard", KEY_ESC, 120);
	assert(!gamepad_is(0));
	begin(BUS_I2C, 1, 1, "panel", BTN_TOUCH, 1);
	assert(!gamepad_is(0));

	// Nobody is told once they do not listen any more.
	begin(BUS_BLUETOOTH, 0x045e, 0x0b13, "Xbox Wireless Controller", BTN_SOUTH, 15);
	plug();
	gamepad_listen(NULL);
	const int before = heard_times;
	put(EV_KEY, BTN_SOUTH, 1);
	for (int i = 0; i < 2000 && !gamepad_held(); i++)
		usleep(1000);
	assert(gamepad_held() && heard_times == before);
	close(to_pad);
	pthread_join(thread, NULL);
	unlink(path);
	rmdir(dir);
	puts("gamepad: PASS");
	return 0;
}
