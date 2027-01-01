#define _GNU_SOURCE
#include "gamepad.h"

#include <errno.h>
#include <linux/input.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "src/system/core/config.h"

// Older headers than the kernel this runs on.
#ifndef BTN_SOUTH
#define BTN_SOUTH 0x130
#endif
#ifndef BTN_DPAD_UP
#define BTN_DPAD_UP 0x220
#define BTN_DPAD_DOWN 0x221
#define BTN_DPAD_LEFT 0x222
#define BTN_DPAD_RIGHT 0x223
#endif

// ---------------------------------------------------------------------------
// which button is where
// ---------------------------------------------------------------------------

// What makes a button held: a key by its code, or an axis at one of its ends.
enum { AXIS_LOW = 0x1000, AXIS_HIGH = 0x2000, AXIS_PULLED = 0x3000, AXIS = 0x3000 };

// The bits' numbers.
enum { UP, DOWN, LEFT, RIGHT, SOUTH, EAST, WEST, NORTH, L, R, L2, R2, SELECT, START, HOME, L3, R3 };

// A pad's keys in the order of their codes, from the first one of the range on.
static const char LETTERS[] = "^v()SEWNLRlr-+H<>"; // of the numbers above; '.' is none

typedef struct {
	const char *name, *order;
	bool nintendo; // A is to the right and means yes
	bool pulled;   // the triggers are the axes Z and RZ
} layout_t;

static const layout_t ANDROID = {"the usual ones", "SE.WN.LRlr-+H<>", false, false};
static const layout_t COUNTED = {"one after another", "SEWNLRlr-+<>HH", false, false};
static const layout_t SONY = {"Sony's", "WSENLRlr-+<>HH", false, false};
static const layout_t XBOX = {"an older Xbox One's", "SEWNLR-+<>H", false, true};
static const layout_t NINTENDO = {"Nintendo's", "SEWNLRlr-+<>H", true, false};
static const layout_t EIGHT = {"8BitDo's", "ESHNW.LRlr-+H<>", true, false};
static const layout_t ZERO = {"8BitDo Zero's", "SE.WN.LRlr-+H<>", true, false};
static const layout_t M30 = {"8BitDo M30's", "WSHLN.RElr-+H", false, false}; // A B C below, X Y Z above
static const layout_t JOYSTICK = {"a joystick's", "NESWLRlr-+<>H", false, false};

#define BITS (8 * sizeof(long))
#define WORDS(count) (((count) + BITS - 1) / BITS)
static bool bit(const unsigned long *of, int which) { return of[(unsigned)which / BITS] >> ((unsigned)which % BITS) & 1; }

static const layout_t *layout_of(int vendor, int product, const unsigned long *keys) {
	int first = 0;
	for (int code = BTN_SOUTH; !first && code <= BTN_THUMBR; code++)
		first = bit(keys, code) ? code : 0;
	if (!first)
		return &JOYSTICK;
	switch (vendor) {
	case 0x054c:
		return &SONY;
	case 0x057e:
		return &NINTENDO;
	case 0x045e:
		return product == 0x02e0 ? &XBOX : &ANDROID;
	case 0x05a0:
		return &ZERO;
	case 0x2820:
		return &EIGHT;
	case 0x2dc8:
		switch (product) {
		case 0x0651:
		case 0x5006:
			return &M30;
		case 0x3012: // these have the letters where an Xbox has them
		case 0x3013:
		case 0x3019:
		case 0x301b:
		case 0x310b:
		case 0x6012:
			return &ANDROID;
		default:
			return &EIGHT;
		}
	default:
		// The usual codes leave out C and Z, or go on to the sticks' own buttons. A
		// dozen without a gap are only counted.
		return (!bit(keys, BTN_C) && !bit(keys, BTN_Z)) || bit(keys, BTN_THUMBL) || bit(keys, BTN_THUMBR) ? &ANDROID : &COUNTED;
	}
}

// ---------------------------------------------------------------------------
// the pads
// ---------------------------------------------------------------------------

#define PADS 4
#define SOURCES 48

typedef struct {
	int least, most;
	bool there;
	int8_t side;  // -1, 1: at that end
	bool pulled;  // away from where it rests, which is its least
} axis_t;

typedef struct {
	bool here;
	char name[64];
	int vendor, product;
	const layout_t *layout;
	struct {
		uint16_t what;
		uint8_t button;
	} source[SOURCES];
	int sources;
	unsigned long down[WORDS(KEY_CNT)];
	axis_t axis[ABS_CNT];
	uint32_t held;
} pad_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;		 // the pads
static pthread_mutex_t telling = PTHREAD_MUTEX_INITIALIZER; // the listener; taken before `lock`
static pad_t pads[PADS];
static int last_used;
static void (*listener)(uint32_t held, int pads);
static uint32_t told_held;
static int told_count;
static bool learning;
static int learned;

static void source(pad_t *pad, int what, int button) {
	for (int i = 0; i < pad->sources; i++)
		if (pad->source[i].what == what)
			return; // the first one said counts
	if (pad->sources < SOURCES) {
		pad->source[pad->sources].what = (uint16_t)what;
		pad->source[pad->sources++].button = (uint8_t)button;
	}
}

static void model(const pad_t *pad, char out[16]) { snprintf(out, 16, "%04x_%04x", pad->vendor, pad->product); }

static void map(pad_t *pad) {
	char key[16], kept[200];
	pad->sources = 0;
	pad->held = 0;
	model(pad, key);
	bool own = config_get_copy("gamepad", key, "", kept, sizeof(kept)) && kept[0];
	if (own) {
		char *at = kept;
		for (int i = 0; i < GAMEPAD_BUTTONS && *at; i++) {
			int what = (int)strtol(at, &at, 10);
			if (what > 0)
				source(pad, what, i);
			at += *at == ',';
		}
	}
	const int from = pad->layout == &JOYSTICK ? BTN_JOYSTICK : BTN_SOUTH;
	for (int i = 0; pad->layout->order[i]; i++) {
		const char *found = strchr(LETTERS, pad->layout->order[i]);
		int button = found ? (int)(found - LETTERS) : -1;
		// What was shown by hand is all there is of those buttons.
		if (button >= 0 && !(own && (button <= R || (button >= SELECT && button <= HOME))))
			source(pad, from + i, button);
	}
	static const struct {
		uint16_t what;
		uint8_t button;
	} ALWAYS[] = {
		{AXIS_LOW | ABS_HAT0X, LEFT}, {AXIS_HIGH | ABS_HAT0X, RIGHT}, {AXIS_LOW | ABS_HAT0Y, UP}, {AXIS_HIGH | ABS_HAT0Y, DOWN},
		{AXIS_LOW | ABS_X, LEFT}, {AXIS_HIGH | ABS_X, RIGHT}, {AXIS_LOW | ABS_Y, UP}, {AXIS_HIGH | ABS_Y, DOWN},
		{BTN_DPAD_UP, UP}, {BTN_DPAD_DOWN, DOWN}, {BTN_DPAD_LEFT, LEFT}, {BTN_DPAD_RIGHT, RIGHT},
		{KEY_UP, UP}, {KEY_DOWN, DOWN}, {KEY_LEFT, LEFT}, {KEY_RIGHT, RIGHT},
		{AXIS_PULLED | ABS_BRAKE, L2}, {AXIS_PULLED | ABS_GAS, R2},
		{KEY_BACK, SELECT}, {KEY_MENU, START}, {KEY_HOMEPAGE, HOME}, {KEY_HOME, HOME},
	};
	for (size_t i = 0; i < sizeof(ALWAYS) / sizeof(ALWAYS[0]); i++)
		source(pad, ALWAYS[i].what, ALWAYS[i].button);
	if (pad->layout->pulled) {
		source(pad, AXIS_PULLED | ABS_Z, L2);
		source(pad, AXIS_PULLED | ABS_RZ, R2);
	}
}

static bool is_on(const pad_t *pad, int what) {
	const int code = what & ~AXIS;
	switch (what & AXIS) {
	case AXIS_LOW:
		return pad->axis[code].side < 0;
	case AXIS_HIGH:
		return pad->axis[code].side > 0;
	case AXIS_PULLED:
		return pad->axis[code].pulled;
	default:
		return code < KEY_CNT && bit(pad->down, code);
	}
}

static void gather(pad_t *pad) {
	uint32_t held = 0;
	for (int i = 0; i < pad->sources; i++)
		if (is_on(pad, pad->source[i].what))
			held |= 1u << pad->source[i].button;
	const uint32_t yes = pad->layout->nintendo ? SCREENLINK_PAD_EAST : SCREENLINK_PAD_SOUTH, no = yes ^ SCREENLINK_PAD_EAST ^ SCREENLINK_PAD_SOUTH;
	held |= (held & yes ? SCREENLINK_PAD_YES : 0) | (held & no ? SCREENLINK_PAD_NO : 0);
	if (held & ~pad->held)
		last_used = (int)(pad - pads);
	pad->held = held;
}

static uint32_t all_held(int *count) {
	uint32_t held = 0;
	*count = 0;
	for (int i = 0; i < PADS; i++)
		if (pads[i].here) {
			held |= pads[i].held;
			(*count)++;
		}
	// The cross and the stick may say opposite things; no console's pad could.
	const uint32_t across = SCREENLINK_PAD_LEFT | SCREENLINK_PAD_RIGHT, along = SCREENLINK_PAD_UP | SCREENLINK_PAD_DOWN, both = SCREENLINK_PAD_SELECT | SCREENLINK_PAD_START;
	if ((held & across) == across)
		held &= ~across;
	if ((held & along) == along)
		held &= ~along;
	if ((held & both) == both)
		held |= SCREENLINK_PAD_HOME;
	return learning ? 0 : held;
}

static void tell(void) {
	pthread_mutex_lock(&telling);
	pthread_mutex_lock(&lock);
	int count;
	uint32_t held = all_held(&count);
	bool news = held != told_held || count != told_count;
	told_held = held;
	told_count = count;
	pthread_mutex_unlock(&lock);
	if (news && listener)
		listener(held, count);
	pthread_mutex_unlock(&telling);
}

static void axis_moved(pad_t *pad, int code, int value) {
	axis_t *axis = &pad->axis[code];
	const long long room = (long long)axis->most - axis->least, off = 2LL * value - axis->least - axis->most; // both twice
	if (room <= 0)
		return;
	const int was = axis->side;
	const long long far = off < 0 ? -off : off;
	// Past the half of its way; back when it is well before that, so that a hand
	// that trembles there is not taken for a tap after another.
	if (far * 2 >= room)
		axis->side = off < 0 ? -1 : 1;
	else if (far * 8 < room * 3 || (off < 0) != (was < 0))
		axis->side = 0;
	const long long pull = (long long)value - axis->least;
	axis->pulled = axis->pulled ? pull * 5 > room : pull * 3 > room;
	if (learning && !learned && axis->side && axis->side != was && (code == ABS_X || code == ABS_Y || (code >= ABS_HAT0X && code <= ABS_HAT3Y)))
		learned = (axis->side < 0 ? AXIS_LOW : AXIS_HIGH) | code;
}

static void key_moved(pad_t *pad, int code, bool down) {
	const unsigned long mask = 1ul << ((unsigned)code % BITS);
	if (down)
		pad->down[(unsigned)code / BITS] |= mask;
	else
		pad->down[(unsigned)code / BITS] &= ~mask;
	if (learning && !learned && down)
		learned = code;
}

static bool wanted(const pad_t *pad, int code) {
	for (int i = 0; i < pad->sources; i++)
		if (pad->source[i].what == code)
			return true;
	return false;
}

bool gamepad_is(int fd) {
	struct input_id id;
	unsigned long keys[WORDS(KEY_CNT)] = {0}, axes[WORDS(ABS_CNT)] = {0};
	// Nothing of the player's own hangs off either; what bluetoothd makes of a Bluetooth
	// LE one says Bluetooth as well.
	if (ioctl(fd, EVIOCGID, &id) < 0 || (id.bustype != BUS_BLUETOOTH && id.bustype != BUS_USB))
		return false;
	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) < 0)
		return false;
	ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(axes)), axes);
	int buttons = 0;
	for (int code = BTN_JOYSTICK; code <= BTN_THUMBR; code++)
		buttons += bit(keys, code);
	bool ways = bit(axes, ABS_X) || bit(axes, ABS_HAT0X) || bit(keys, BTN_DPAD_UP);
	return buttons >= 2 && ways && !bit(keys, BTN_TOUCH);
}

void gamepad_read(int fd, const char *node) {
	struct input_id id = {0};
	unsigned long keys[WORDS(KEY_CNT)] = {0}, axes[WORDS(ABS_CNT)] = {0};
	ioctl(fd, EVIOCGID, &id);
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
	ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(axes)), axes);
	pad_t *pad = NULL;
	pthread_mutex_lock(&lock);
	for (int i = 0; i < PADS && !pad; i++)
		if (!pads[i].here)
			pad = &pads[i];
	if (!pad) {
		pthread_mutex_unlock(&lock);
		return;
	}
	memset(pad, 0, sizeof(*pad));
	pad->here = true;
	pad->vendor = id.vendor;
	pad->product = id.product;
	if (ioctl(fd, EVIOCGNAME(sizeof(pad->name) - 1), pad->name) < 0)
		pad->name[0] = '\0';
	for (int i = 0; i < ABS_CNT; i++) {
		struct input_absinfo info;
		// Where it is now is not asked: before the pad's first word that is 0, which
		// is the far left of many a stick.
		if (bit(axes, i) && ioctl(fd, EVIOCGABS(i), &info) >= 0) {
			pad->axis[i].least = info.minimum;
			pad->axis[i].most = info.maximum;
		}
	}
	pad->layout = layout_of(pad->vendor, pad->product, keys);
	map(pad);
	last_used = (int)(pad - pads);
	const char *how = pad->layout->name;
	pthread_mutex_unlock(&lock);
	printf("input: %s is a gamepad (%s, %04x:%04x), its buttons are %s%s\n", node, pad->name, id.vendor, id.product, how, gamepad_kept() ? ", some shown by hand" : "");
	tell();

	int strangers = 0;
	for (;;) {
		struct input_event event[32];
		ssize_t got = read(fd, event, sizeof(event));
		if (got < 0 && errno == EINTR)
			continue;
		if (got < (ssize_t)sizeof(event[0]))
			break; // it is gone
		pthread_mutex_lock(&lock);
		for (size_t i = 0; i < (size_t)got / sizeof(event[0]); i++) {
			const struct input_event *one = &event[i];
			if (one->type == EV_KEY && one->code < KEY_CNT) {
				key_moved(pad, one->code, one->value != 0);
				if (one->value == 1 && strangers < 16 && !wanted(pad, one->code)) {
					strangers++;
					printf("input: %s has a button nobody knows, %d\n", node, one->code);
				}
			} else if (one->type == EV_ABS && one->code < ABS_CNT)
				axis_moved(pad, one->code, one->value);
			else if (one->type == EV_SYN && one->code == SYN_DROPPED) { // more was said than was listened to
				memset(pad->down, 0, sizeof(pad->down));
				ioctl(fd, EVIOCGKEY(sizeof(pad->down)), pad->down);
				for (int k = 0; k < ABS_CNT; k++) {
					struct input_absinfo info;
					if (pad->axis[k].most > pad->axis[k].least && ioctl(fd, EVIOCGABS(k), &info) >= 0)
						axis_moved(pad, k, info.value);
				}
			}
		}
		gather(pad);
		pthread_mutex_unlock(&lock);
		tell();
	}

	pthread_mutex_lock(&lock);
	pad->here = false;
	pad->held = 0;
	pthread_mutex_unlock(&lock);
	printf("input: %s is gone (gamepad)\n", node);
	tell();
}

void gamepad_listen(void (*to)(uint32_t held, int pads)) {
	pthread_mutex_lock(&telling);
	listener = to;
	pthread_mutex_unlock(&telling);
}

uint32_t gamepad_held(void) {
	pthread_mutex_lock(&lock);
	uint32_t held = told_held;
	pthread_mutex_unlock(&lock);
	return held;
}

int gamepad_count(void) {
	pthread_mutex_lock(&lock);
	int count = told_count;
	pthread_mutex_unlock(&lock);
	return count;
}

// The one used last, or any there is. With the lock held.
static pad_t *current(void) {
	pad_t *pad = pads[last_used].here ? &pads[last_used] : NULL;
	for (int i = 0; i < PADS && !pad; i++)
		if (pads[i].here)
			pad = &pads[i];
	return pad;
}

bool gamepad_name(char *out, size_t size) {
	pthread_mutex_lock(&lock);
	const pad_t *pad = current();
	snprintf(out, size, "%s", pad ? pad->name : "");
	pthread_mutex_unlock(&lock);
	return pad != NULL;
}

// ---------------------------------------------------------------------------
// shown by hand
// ---------------------------------------------------------------------------

void gamepad_learn(bool on) {
	pthread_mutex_lock(&lock);
	learning = on;
	learned = 0;
	pthread_mutex_unlock(&lock);
	tell();
}

int gamepad_learned(void) {
	pthread_mutex_lock(&lock);
	int what = learned;
	learned = 0;
	pthread_mutex_unlock(&lock);
	return what;
}

// Takes in what is kept for this model now.
static void again(int vendor, int product) {
	pthread_mutex_lock(&lock);
	for (int i = 0; i < PADS; i++)
		if (pads[i].here && pads[i].vendor == vendor && pads[i].product == product)
			map(&pads[i]);
	pthread_mutex_unlock(&lock);
	tell();
}

static bool which(int *vendor, int *product, char key[16]) {
	pthread_mutex_lock(&lock);
	const pad_t *pad = current();
	if (pad) {
		*vendor = pad->vendor;
		*product = pad->product;
		model(pad, key);
	}
	pthread_mutex_unlock(&lock);
	return pad != NULL;
}

void gamepad_keep(const int of[GAMEPAD_BUTTONS]) {
	int vendor, product, length = 0;
	char key[16], all[200] = "";
	if (!which(&vendor, &product, key))
		return;
	for (int i = 0; i < GAMEPAD_BUTTONS; i++)
		length += snprintf(all + length, sizeof(all) - (size_t)length, "%s%d", i ? "," : "", of[i]);
	config_set("gamepad", key, all);
	config_save();
	again(vendor, product);
}

void gamepad_forget(void) {
	int vendor, product;
	char key[16];
	if (!which(&vendor, &product, key))
		return;
	config_set("gamepad", key, "");
	config_save();
	again(vendor, product);
}

bool gamepad_kept(void) {
	int vendor, product;
	char key[16], kept[200];
	return which(&vendor, &product, key) && config_get_copy("gamepad", key, "", kept, sizeof(kept)) && kept[0];
}

// ---------------------------------------------------------------------------

#ifdef HOST_BUILD
void gamepad_test(uint32_t held, int count) {
	pthread_mutex_lock(&lock);
	for (int i = 0; i < PADS; i++) {
		if (i < count && !pads[i].here) {
			memset(&pads[i], 0, sizeof(pads[i]));
			pads[i].layout = &ANDROID;
			snprintf(pads[i].name, sizeof(pads[i].name), "%s", "Xbox Wireless Controller");
			pads[i].vendor = 0x045e;
			pads[i].product = 0x0b13;
		}
		pads[i].here = i < count;
		pads[i].held = i || !count ? 0 : held;
	}
	pthread_mutex_unlock(&lock);
	tell();
}

void gamepad_test_learned(int what) {
	pthread_mutex_lock(&lock);
	learned = learning ? what : 0;
	pthread_mutex_unlock(&lock);
}
#endif
