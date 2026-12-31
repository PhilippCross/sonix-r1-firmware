#include "words.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data.h"

bool russian;

static char *place(void) {
	static char texts[16][400];
	static unsigned next;
	return texts[next++ % 16];
}

const char *say(const char *format, ...) {
	char *out = place();
	va_list args;
	va_start(args, format);
	vsnprintf(out, 400, format, args);
	va_end(args);
	return out;
}

const char *form(long n, const char *en, const char *ru) {
	const char *all = L(en, ru);
	long tens = labs(n) % 100, ones = tens % 10;
	int which = !russian ? n != 1 : tens > 10 && tens < 20 ? 2 : ones == 1 ? 0 : ones >= 2 && ones <= 4 ? 1 : 2;
	for (; which > 0 && strchr(all, '|'); which--)
		all = strchr(all, '|') + 1;
	return say("%.*s", (int)strcspn(all, "|"), all);
}

const char *many(long n, const char *en, const char *ru) {
	const char *word = form(n, en, ru);
	if (n >= 10000)
		return say("%ld %03ld %s", n / 1000, n % 1000, word); // a space that does not break
	return say("%ld %s", n, word);
}

const char *span(uint32_t seconds) {
	uint32_t minutes = (seconds + 30) / 60, hours = minutes / 60;
	if (!minutes)
		return L("under a minute", "меньше минуты");
	if (!hours)
		return say(L("%u min", "%u мин"), minutes);
	if (hours >= 100 || minutes % 60 == 0)
		return say(L("%u h", "%u ч"), (minutes + 30) / 60);
	return say(L("%u h %u min", "%u ч %u мин"), hours, minutes % 60);
}

const char *percent(long part, long whole) {
	long of = whole > 0 ? (part * 100 + whole / 2) / whole : 0;
	return part > 0 && !of ? L("<1%", "<1 %") : say(L("%ld%%", "%ld %%"), of);
}

const char *month_name(int month, bool alone) {
	static const char *const EN[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
	static const char *const RU[] = {"Январь", "Февраль", "Март", "Апрель", "Май", "Июнь", "Июль", "Август", "Сентябрь", "Октябрь", "Ноябрь", "Декабрь"};
	static const char *const OF[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
	return russian ? (alone ? RU : OF)[month % 12] : EN[month % 12];
}

const char *weekday_name(int day, bool short_one) {
	static const char *const EN[] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
	static const char *const RU[] = {"Понедельник", "Вторник", "Среда", "Четверг", "Пятница", "Суббота", "Воскресенье"};
	static const char *const SHORT[] = {"Пн", "Вт", "Ср", "Чт", "Пт", "Сб", "Вс"};
	return short_one ? (russian ? SHORT[day] : say("%.2s", EN[day])) : (russian ? RU : EN)[day];
}

const char *date_of(int day) {
	int y, m, d;
	day_date(day, &y, &m, &d);
	return russian ? say("%d %s", d, month_name(m, false)) : say("%s %d", month_name(m, false), d);
}

const char *date_long(int day) {
	int y, m, d;
	day_date(day, &y, &m, &d);
	return say(L("%s, %d", "%s %d"), date_of(day), y);
}

const char *range_of(int from, int to) {
	int y1, m1, d1, y2, m2, d2;
	day_date(from, &y1, &m1, &d1);
	day_date(to, &y2, &m2, &d2);
	if (m1 != m2)
		return say("%s – %s", date_of(from), date_of(to));
	return russian ? say("%d–%d %s", d1, d2, month_name(m1, false)) : say("%s %d–%d", month_name(m1, false), d1, d2);
}
