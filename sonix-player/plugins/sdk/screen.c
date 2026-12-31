#define _GNU_SOURCE
#include <errno.h>
#include <linux/futex.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "sonix.h"
#include "src/system/plugins/screenlink.h"

static screenlink_memory_t *memory;
static sonix_look_t look;
static int sound_rate;
static bool leaving;

static void number_wait(volatile uint32_t *number, uint32_t seen, int ms) {
	struct timespec most = {ms / 1000, (long)(ms % 1000) * 1000000L};
	syscall(SYS_futex, number, FUTEX_WAIT, seen, &most, NULL, 0);
}

static void number_moved(volatile uint32_t *number) { syscall(SYS_futex, number, FUTEX_WAKE, 1, NULL, NULL, 0); }

// ---------------------------------------------------------------------------
// talking
// ---------------------------------------------------------------------------

static void say(uint16_t kind, int a, int b, int c, const char *text) {
	screenlink_message_t message = {.kind = kind, .a = a, .b = b, .c = c};
	size_t length = text ? strlen(text) : 0;
	if (length > SCREENLINK_TEXT_MAX - 1) {
		length = SCREENLINK_TEXT_MAX - 1;
		while (length && ((unsigned char)text[length] & 0xc0) == 0x80)
			length--;
	}
	if (length)
		memcpy(message.text, text, length);
	message.count = (uint16_t)length;
	send(SCREENLINK_SOCKET, &message, SCREENLINK_HEAD + length, MSG_NOSIGNAL);
}

static uint16_t to565(uint32_t rgb) { return SONIX_RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255); }

const sonix_look_t *sonix_open(int rate, int buffer_ms) {
	screenlink_memory_t head;
	if (pread(SCREENLINK_MEMORY, &head, sizeof(head), 0) != sizeof(head) || head.version != SCREENLINK_VERSION)
		return NULL;
	void *at = mmap(NULL, head.bytes, PROT_READ | PROT_WRITE, MAP_SHARED, SCREENLINK_MEMORY, 0);
	if (at == MAP_FAILED)
		return NULL;
	memory = at;
	sound_rate = rate;
	look = (sonix_look_t){
		.width = (int)head.width,
		.height = (int)head.height,
		.dark = head.dark != 0,
		.text_size = (int)head.text_size,
		.background = to565(head.background),
		.surface = to565(head.surface),
		.text = to565(head.text),
		.dim = to565(head.dim),
		.accent = to565(head.accent),
		.on_accent = to565(head.on_accent),
	};
	say(SCREENLINK_HELLO, rate, buffer_ms, 0, NULL);
	return &look;
}

const sonix_look_t *sonix_look(void) { return &look; }

void sonix_say(const char *text) { say(SCREENLINK_SAY, 0, 0, 0, text); }

void sonix_awake(bool on) {
	static int last = -1;
	if (last != on)
		say(SCREENLINK_AWAKE, on, 0, 0, NULL);
	last = on;
}

// What came while something else was waited for.
#define WAITING 32
static sonix_event_t waiting[WAITING];
static unsigned waiting_first, waiting_end;
static bool written;
static int written_w, written_h;
static int fingers;

// Reads one message. True when it is an event.
static bool hear(sonix_event_t *event, int ms) {
	struct pollfd on = {.fd = SCREENLINK_SOCKET, .events = POLLIN};
	memset(event, 0, sizeof(*event));
	if (poll(&on, 1, ms) <= 0)
		return false;
	screenlink_message_t message;
	memset(&message, 0, sizeof(message));
	ssize_t got = recv(SCREENLINK_SOCKET, &message, sizeof(message), MSG_DONTWAIT);
	if (got < 0 && (errno == EAGAIN || errno == EINTR))
		return false;
	if (got <= 0) // the player is gone
		message.kind = SCREENLINK_QUIT;
	switch (message.kind) {
	case SCREENLINK_TOUCH:
		event->kind = SONIX_TOUCH;
		event->count = message.count > SCREENLINK_CONTACTS ? SCREENLINK_CONTACTS : message.count;
		for (int i = 0; i < event->count; i++)
			event->at[i] = (sonix_finger_t){message.at[i].x, message.at[i].y, message.at[i].id};
		return true;
	case SCREENLINK_KEY:
		event->kind = SONIX_KEY;
		event->key = message.a;
		return true;
	case SCREENLINK_PAD:
		event->kind = SONIX_PAD;
		event->key = message.a;
		event->count = message.b;
		return true;
	case SCREENLINK_HIDE:
		event->kind = SONIX_HIDE;
		return true;
	case SCREENLINK_SHOW:
		event->kind = SONIX_SHOW;
		return true;
	case SCREENLINK_MUTE:
		event->kind = SONIX_MUTE;
		event->key = message.a;
		return true;
	case SCREENLINK_QUIT:
		leaving = true;
		event->kind = SONIX_QUIT;
		return true;
	case SCREENLINK_PING:
		say(SCREENLINK_PONG, 0, 0, 0, NULL);
		return false;
	case SCREENLINK_WRITTEN:
		written = true;
		written_w = message.a;
		written_h = message.b;
		return false;
	default:
		return false;
	}
}

static int pad;
static bool by_pad;

static sonix_event_kind_t told(sonix_event_t *event) {
	if (event->kind == SONIX_TOUCH) {
		fingers = event->count;
		by_pad = by_pad && !fingers;
	} else if (event->kind == SONIX_PAD) {
		event->down = event->key & ~pad;
		pad = event->key;
		by_pad = event->count && (by_pad || event->down);
	}
	return event->kind;
}

int sonix_fingers(void) { return fingers; }
bool sonix_by_pad(void) { return by_pad; }

_Static_assert((int)SONIX_PAD_NO == (int)SCREENLINK_PAD_NO && (int)SONIX_PAD_HOME == (int)SCREENLINK_PAD_HOME && (int)SONIX_PAD_SOUTH == (int)SCREENLINK_PAD_SOUTH, "the pad's buttons are the player's");

sonix_event_kind_t sonix_next(sonix_event_t *event, int ms) {
	sonix_event_t unused;
	event = event ? event : &unused;
	if (leaving) {
		memset(event, 0, sizeof(*event));
		return event->kind = SONIX_QUIT;
	}
	if (waiting_first != waiting_end) {
		*event = waiting[waiting_first++ % WAITING];
		return told(event);
	}
	int64_t until = sonix_now_us() + (int64_t)ms * 1000;
	do {
		int64_t left = (until - sonix_now_us() + 999) / 1000;
		if (hear(event, left > 0 ? (int)left : 0))
			return told(event);
	} while (sonix_now_us() < until);
	return event->kind = SONIX_NOTHING;
}

// ---------------------------------------------------------------------------
// pictures
// ---------------------------------------------------------------------------

static uint32_t back;					 // the one that is drawn into
static uint32_t last_shown = UINT32_MAX; // the one the last picture is in
static uint32_t pictures;				 // shown so far
static bool begun;

static uint16_t *picture_at(uint32_t which) {
	return (uint16_t *)((uint8_t *)memory + memory->pictures_at) + (size_t)which * memory->width * memory->height;
}

static void bring(const uint16_t *from, uint16_t *to, int x, int y, int w) {
	if (w > 0) {
		size_t at = (size_t)y * memory->width + (size_t)x;
		memcpy(to + at, from + at, (size_t)w * 2);
	}
}

sonix_surface_t sonix_begin(const sonix_area_t *own) {
	uint16_t *to = picture_at(back);
	if (!begun && last_shown != UINT32_MAX) {
		// What the pictures shown since this one was drawn have changed.
		const uint16_t *from = picture_at(last_shown);
		uint32_t had = memory->number[back];
		int x1 = 0, y1 = 0, x2 = look.width, y2 = look.height;
		if (had && pictures - had < SCREENLINK_CHANGED) {
			x1 = look.width, y1 = look.height, x2 = 0, y2 = 0;
			for (uint32_t n = had + 1; n <= pictures; n++) {
				screenlink_area_t one = memory->changed[n % SCREENLINK_CHANGED];
				if (own && one.x >= own->x && one.y >= own->y && one.x + one.w <= own->x + own->w && one.y + one.h <= own->y + own->h)
					continue;
				x1 = one.x < x1 ? one.x : x1;
				y1 = one.y < y1 ? one.y : y1;
				x2 = one.x + one.w > x2 ? one.x + one.w : x2;
				y2 = one.y + one.h > y2 ? one.y + one.h : y2;
			}
		}
		for (int y = y1; y < y2; y++) {
			if (own && y >= own->y && y < own->y + own->h) {
				bring(from, to, x1, y, (own->x < x2 ? own->x : x2) - x1);
				int right = own->x + own->w > x1 ? own->x + own->w : x1;
				bring(from, to, right, y, x2 - right);
			} else
				bring(from, to, x1, y, x2 - x1);
		}
	}
	begun = true;
	return (sonix_surface_t){to, look.width, look.height, 1, look.width};
}

void sonix_show(sonix_area_t changed) {
	int x1 = changed.x > 0 ? changed.x : 0, y1 = changed.y > 0 ? changed.y : 0;
	int x2 = changed.x + changed.w < look.width ? changed.x + changed.w : look.width;
	int y2 = changed.y + changed.h < look.height ? changed.y + changed.h : look.height;
	if (!begun || x2 <= x1 || y2 <= y1)
		return;
	begun = false;
	pictures++;
	memory->changed[pictures % SCREENLINK_CHANGED] = (screenlink_area_t){(int16_t)x1, (int16_t)y1, (int16_t)(x2 - x1), (int16_t)(y2 - y1)};
	memory->number[back] = pictures;
	last_shown = back;
	back = __atomic_exchange_n(&memory->middle, back | SCREENLINK_FRESH, __ATOMIC_ACQ_REL) & 3u;
	say(SCREENLINK_PICTURE, 0, 0, 0, NULL);
}

sonix_surface_t sonix_turned(sonix_surface_t on, int side) {
	if (side > 0)
		return (sonix_surface_t){on.at + (on.width - 1) * on.step_x, on.height, on.width, on.step_y, -on.step_x};
	if (side < 0)
		return (sonix_surface_t){on.at + (on.height - 1) * on.step_y, on.height, on.width, -on.step_y, on.step_x};
	return on;
}

sonix_area_t sonix_turned_area(sonix_area_t a, int side) {
	if (side > 0)
		return (sonix_area_t){look.width - a.y - a.h, a.x, a.h, a.w};
	if (side < 0)
		return (sonix_area_t){a.y, look.height - a.x - a.w, a.h, a.w};
	return a;
}

void sonix_turned_finger(sonix_finger_t *finger, int side) {
	int x = finger->x, y = finger->y;
	if (side) {
		finger->x = side > 0 ? y : look.height - 1 - y;
		finger->y = side > 0 ? look.width - 1 - x : x;
	}
}

// ---------------------------------------------------------------------------
// words
// ---------------------------------------------------------------------------

bool sonix_words(sonix_words_t *out, const char *text, int size, int width, int lines, int flags) {
	sonix_words_free(out);
	if (!memory || leaving || !text[0])
		return false;
	written = false;
	say(SCREENLINK_WRITE, size, width, flags | (lines > 0 ? lines : 1) * SCREENLINK_LINES, text);
	int64_t until = sonix_now_us() + 1500000;
	while (!written && !leaving && sonix_now_us() < until) {
		sonix_event_t event;
		if (hear(&event, 100) && event.kind != SONIX_QUIT && waiting_end - waiting_first < WAITING)
			waiting[waiting_end++ % WAITING] = event;
	}
	size_t bytes = (size_t)written_w * (size_t)written_h;
	if (!written || !bytes || bytes > SCREENLINK_TEXT_BYTES || !(out->at = malloc(bytes)))
		return false;
	memcpy(out->at, (const uint8_t *)memory + memory->text_at, bytes);
	out->width = written_w;
	out->height = written_h;
	return true;
}

void sonix_words_free(sonix_words_t *words) {
	free(words->at);
	*words = (sonix_words_t){0, 0, NULL};
}

// ---------------------------------------------------------------------------
// sound
// ---------------------------------------------------------------------------

int sonix_sound_waiting(void) { return (int)(memory->sound_put - __atomic_load_n(&memory->sound_taken, __ATOMIC_ACQUIRE)); }
uint32_t sonix_sound_given(void) { return memory->sound_put; }

int sonix_sound(const int16_t *frames, int count) {
	int room = (int)SCREENLINK_SOUND_FRAMES - sonix_sound_waiting();
	int16_t *ring = (int16_t *)((uint8_t *)memory + memory->sound_at);
	uint32_t put = memory->sound_put;
	count = count < room ? count : room;
	for (int done = 0; done < count;) {
		int at = (int)((put + (uint32_t)done) % SCREENLINK_SOUND_FRAMES), some = (int)SCREENLINK_SOUND_FRAMES - at;
		some = some < count - done ? some : count - done;
		memcpy(ring + at * 2, frames + done * 2, (size_t)some * 4);
		done += some;
	}
	if (count > 0) {
		__atomic_store_n(&memory->sound_put, put + (uint32_t)count, __ATOMIC_RELEASE);
		number_moved(&memory->sound_put);
	}
	return count;
}

bool sonix_sound_wait(int most, int ms) {
	int64_t until = sonix_now_us() + (int64_t)ms * 1000;
	for (;;) {
		uint32_t taken = __atomic_load_n(&memory->sound_taken, __ATOMIC_ACQUIRE);
		if ((int)(memory->sound_put - taken) <= most)
			return true;
		int64_t left = (until - sonix_now_us() + 999) / 1000;
		if (left <= 0)
			return false;
		number_wait(&memory->sound_taken, taken, (int)left);
	}
}

void sonix_sound_hold(bool on) {
	memory->sound_hold = on;
	__sync_synchronize();
	number_moved(&memory->sound_put);
}

void sonix_sound_drop(void) {
	__atomic_store_n(&memory->sound_skip, memory->sound_put, __ATOMIC_RELEASE);
	number_moved(&memory->sound_put);
}

uint32_t sonix_sound_heard(void) {
	uint32_t turn, heard, at, taken;
	do {
		turn = __atomic_load_n(&memory->clock_turn, __ATOMIC_ACQUIRE);
		heard = memory->sound_heard;
		at = memory->sound_heard_at;
		taken = memory->sound_taken;
		__sync_synchronize();
	} while ((turn & 1) || turn != memory->clock_turn);
	if (!turn || (int32_t)(taken - heard) <= 0)
		return heard;
	uint32_t since = (uint32_t)sonix_now_us() - at, more = (uint32_t)((uint64_t)since * (uint32_t)sound_rate / 1000000u);
	return more < taken - heard ? heard + more : taken;
}
