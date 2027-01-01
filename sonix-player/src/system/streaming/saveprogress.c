#include "saveprogress.h"

#include <stdbool.h>

#include "src/system/streaming/yandexdl.h"
#ifdef SONIX_ZVUK
#include "src/system/streaming/zvukdl.h"
#endif

typedef struct {
	int parts, whole; // in hundredths of a file, and in files
	bool active, saved;
} sum_t;

static void add(sum_t *sum, bool active, bool stopped, int done, int failed, int queued, int percent) {
	if (stopped) {
		return; // winding down, or over: there is nothing to wait for
	}
	sum->active = sum->active || active;
	sum->saved = sum->saved || done > 0;
	if (active) {
		sum->parts += (done + failed) * 100 + (percent > 0 ? percent : 0);
		sum->whole += done + failed + queued + 1;
	}
}

int saveprogress_percent(void) {
	sum_t sum = {0};
	yandexdl_status_t yandex;
	yandexdl_status(&yandex);
	add(&sum, yandex.active, yandex.stopped, yandex.done, yandex.failed, yandex.queued, yandex.percent);
#ifdef SONIX_ZVUK
	zvukdl_status_t zvuk;
	zvukdl_status(&zvuk);
	add(&sum, zvuk.active, zvuk.stopped, zvuk.done, zvuk.failed, zvuk.queued, zvuk.percent);
#endif
	if (!sum.active) {
		return sum.saved ? SAVEPROGRESS_DONE : SAVEPROGRESS_NONE;
	}
	int percent = sum.parts / sum.whole;
	return percent > 99 ? 99 : percent;
}
