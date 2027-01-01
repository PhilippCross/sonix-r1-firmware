// The pages of the listening statistics. Each is made anew from the log: data.c reads it,
// words.c says it, here is what is worth saying.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../sdk/sonix.h"
#include "data.h"
#include "words.h"

#define LIST_MOST 100
#define SESSION_GAP 1200 // seconds of silence that end a sitting
#define DOT " · "

// ---------------------------------------------------------------------------
// periods
// ---------------------------------------------------------------------------

typedef struct {
	char kind; // 'w', 'm', 'y' or 'a' for all of it
	int back;  // how many of them ago
	int from, to;
} period_t;

static int today, first_day; // of the log, today when it has none

static period_t period_of(char kind, int back) {
	period_t p = {kind, back, first_day, today};
	int y, m, d;
	day_date(today, &y, &m, &d);
	if (kind == 'w') {
		p.to = today - 7 * back; // up to now: one from Monday on is empty half of the time
		p.from = p.to - 6;
	} else if (kind == 'm') {
		p.from = day_from(y, m - back, 1);
		p.to = day_from(y, m - back + 1, 1) - 1;
	} else if (kind == 'y') {
		p.from = day_from(y - back, 0, 1);
		p.to = day_from(y - back + 1, 0, 1) - 1;
	}
	return p;
}

static const char *period_name(const period_t *p) {
	int y, m, d;
	day_date(p->from, &y, &m, &d);
	return p->kind == 'w' ? !p->back ? L("The last 7 days", "Последние 7 дней") : range_of(p->from, p->to) : p->kind == 'm' ? say("%s %d", month_name(m, true), y) : p->kind == 'y' ? say(L("%d", "%d год"), y) : L("All time", "За всё время");
}

static const char *period_open(const char *page, const period_t *p) { return say("%s:%c:%d", page, p->kind, p->back); }

// All that was on in it, books and stations as well.
static uint32_t heard_in(int from, int to) {
	uint32_t all = 0;
	for (int i = 0; i < listens_count; i++)
		if (listens[i].day >= from && listens[i].day <= to)
			all += listens[i].heard;
	return all;
}

// ---------------------------------------------------------------------------
// lines of a page
// ---------------------------------------------------------------------------

static void begin(const char *title) {
	page_open(NULL, '{');
	page_text("title", "%s", title);
}
static void end(void) { page_close(); }

static void heading(const char *title) {
	begin(title);
	page_flag("heading", true);
	end();
}

static void line(const char *title, const char *note, const char *value, const char *open) {
	begin(title);
	if (note)
		page_text("note", "%s", note);
	if (value)
		page_text("value", "%s", value);
	if (open)
		page_text("open", "%s", open);
	end();
}

static void big(const char *title, const char *what, const char *note) {
	begin(title);
	page_text("big", "%s", what);
	if (note)
		page_text("note", "%s", note);
	end();
}

static void shared(const char *title, const char *note, const char *value, long part, long whole) {
	begin(title);
	if (note)
		page_text("note", "%s", note);
	if (value)
		page_text("value", "%s", value);
	page_number("share", whole > 0 ? (part * 100 + whole / 2) / whole : 0);
	end();
}

static bool on_card(int id) {
	const char *file = id >= 0 ? track[id].file : NULL;
	return file && file[0] && file[0] != '/' && access(say("%s/%s", sonix_card(), file), R_OK) == 0;
}

static void cover(int id) {
	if (id >= 0 && track[id].file && track[id].file[0] && track[id].file[0] != '/')
		page_text("cover", "%s", track[id].file);
}

static const char *artist_of(int id) { return id >= 0 && track[id].artist >= 0 ? artists.at[track[id].artist].name : ""; }

static const char *times(long n) { return many(n, "time|times", "раз|раза|раз"); }
static const char *plays(long n) { return many(n, "play|plays", "прослушивание|прослушивания|прослушиваний"); }

// A track of a list: tapped, it is played.
static void track_line(int id, const char *note, const char *value) {
	begin(tracks.at[id].name);
	if (note && note[0])
		page_text("note", "%s", note);
	if (value)
		page_text("value", "%s", value);
	cover(id);
	if (on_card(id))
		page_text("play", "%s", track[id].file);
	end();
}

// "Play all of these": the first of them that are on the card.
static void play_all(const char *title, const char *note, const int *order, int count) {
	begin(title);
	if (note)
		page_text("note", "%s", note);
	page_open("play", '[');
	for (int i = 0, n = 0; i < count && n < LIST_MOST; i++)
		if (on_card(order[i])) {
			page_text(NULL, "%s", track[order[i]].file);
			n++;
		}
	page_close();
	end();
}

// ---------------------------------------------------------------------------
// the most played
// ---------------------------------------------------------------------------

typedef enum { ARTISTS, ALBUMS, TRACKS } top_t;
static names_t *top_names(top_t of) { return of == ARTISTS ? &artists : of == ALBUMS ? &albums : &tracks; }

static void top_line(top_t of, int id, uint32_t most) {
	const name_t *name = &top_names(of)->at[id];
	if (of == TRACKS) {
		track_line(id, artist_of(id), times(name->plays));
		return;
	}
	begin(name->name);
	page_text("note", "%s", of == ALBUMS && artist_of(name->track)[0] ? say("%s" DOT "%s", artist_of(name->track), span(name->heard)) : name->plays ? say("%s" DOT "%s", span(name->heard), times(name->plays)) : span(name->heard));
	cover(name->track);
	page_number("share", most ? (long)((uint64_t)name->heard * 100 / most) : 0);
	page_text("open", "%s=%s", of == ARTISTS ? "artist" : "album", name->key);
	end();
}

static void top_part(top_t of, const char *title, const char *all, const char *page, const period_t *p) {
	int count, *order = ranking(top_names(of), of == TRACKS, &count);
	if (count) {
		heading(title);
		for (int i = 0; i < count && i < 3; i++)
			top_line(of, order[i], top_names(of)->at[order[0]].heard);
		if (count > 3)
			line(all, NULL, say("%d", count), period_open(page, p));
	}
	free(order);
}

static void top_page(top_t of, const period_t *p) {
	count_period(p->from, p->to);
	int count, *order = ranking(top_names(of), of == TRACKS, &count);
	page_text("title", "%s", of == ARTISTS ? L("Artists", "Исполнители") : of == ALBUMS ? L("Albums", "Альбомы") : L("Tracks", "Треки"));
	page_text("text", "%s", period_name(p));
	page_open("items", '[');
	if (of == TRACKS && count > 1)
		play_all(L("Play them all", "Включить все"), L("From the most played down", "Начиная с самого частого"), order, count);
	for (int i = 0; i < count && i < LIST_MOST; i++)
		top_line(of, order[i], top_names(of)->at[order[0]].heard);
	page_close();
	free(order);
}

// ---------------------------------------------------------------------------
// when
// ---------------------------------------------------------------------------

static void hours_part(const period_t *p) {
	uint32_t at[7][24] = {{0}}, most = 0, all = 0, days[7] = {0}, hours[24] = {0};
	for (int i = 0; i < listens_count; i++) {
		const listen_t *one = &listens[i];
		if (one->day < p->from || one->day > p->to)
			continue;
		// A long one goes over into the next hours.
		uint32_t left = one->heard, into = (uint32_t)((int64_t)one->when - day_start(one->day)) % 3600;
		for (int k = one->day * 24 + one->hour; left; k++, into = 0) {
			uint32_t some = left < 3600 - into ? left : 3600 - into;
			int day = weekday(k / 24), hour = k % 24;
			at[day][hour] += some;
			days[day] += some;
			hours[hour] += some;
			all += some;
			left -= some;
		}
	}
	if (!all)
		return;
	int day = 0, hour = 0;
	for (int d = 0; d < 7; d++) {
		day = days[d] > days[day] ? d : day;
		for (int h = 0; h < 24; h++)
			most = at[d][h] > most ? at[d][h] : most;
	}
	for (int h = 0; h < 24; h++)
		hour = hours[h] > hours[hour] ? h : hour;
	static const struct {
		int from;
		const char *en, *ru;
	} PART[] = {{5, "in the morning", "утром"}, {11, "in the daytime", "днём"}, {17, "in the evening", "вечером"}, {23, "at night", "ночью"}};
	uint32_t parts[4] = {0};
	for (int h = 0; h < 24; h++)
		parts[h < 5 || h >= 23 ? 3 : h < 11 ? 0 : h < 17 ? 1 : 2] += hours[h];
	int part = 0;
	for (int i = 1; i < 4; i++)
		part = parts[i] > parts[part] ? i : part;

	heading(L("When you listen", "Когда вы слушаете"));
	begin(say(L("Mostly %s", "Чаще всего %s"), L(PART[part].en, PART[part].ru)));
	page_text("note", L("%s of the time. The busiest day is %s, the busiest hour begins at %d:00", "%s времени. Самый музыкальный день — %s, самый музыкальный час — с %d:00"), percent(parts[part], all), russian ? ((const char *[]){"понедельник", "вторник", "среда", "четверг", "пятница", "суббота", "воскресенье"})[day] : weekday_name(day, false), hour);
	page_open("grid", '[');
	for (int d = 0; d < 7; d++) {
		char row[25] = "";
		for (int h = 0; h < 24; h++)
			row[h] = (char)(at[d][h] ? '1' + (int)(8.0 * sqrt((double)at[d][h] / most)) : '0');
		page_text(NULL, "%s", row);
	}
	page_close();
	page_open("rows", '[');
	for (int d = 0; d < 7; d++)
		page_text(NULL, "%s", weekday_name(d, true));
	page_close();
	page_open("labels", '[');
	for (int i = 0; i < 4; i++)
		page_text(NULL, "%d", i * 6);
	page_close();
	end();
}

// ---------------------------------------------------------------------------
// the first page
// ---------------------------------------------------------------------------

static void bars_part(const period_t *p) {
	int count = p->kind == 'y' ? 12 : p->to - p->from + 1, from[31], to[31], y, m, d, y2;
	bool years = false;
	day_date(p->from, &y, &m, &d);
	if (p->kind == 'a') {
		day_date(p->to, &y2, &d, &d);
		int month, date;
		day_date(p->to, &y2, &month, &date);
		count = (y2 - y) * 12 + month - m + 1;
		years = count > 24;
		count = years ? (y2 - y + 1 > 31 ? 31 : y2 - y + 1) : count;
	}
	bool days = p->kind == 'w' || p->kind == 'm';
	uint32_t value[31] = {0}, best = 0;
	int plays_of[31] = {0}, chosen = -1;
	for (int i = 0; i < count; i++) {
		from[i] = days ? p->from + i : years ? day_from(y + i, 0, 1) : day_from(y, (p->kind == 'a' ? m : 0) + i, 1);
		to[i] = days ? from[i] : (years ? day_from(y + i + 1, 0, 1) : day_from(y, (p->kind == 'a' ? m : 0) + i + 1, 1)) - 1;
	}
	for (int k = 0; k < listens_count; k++) {
		int day = listens[k].day;
		if (day < p->from || day > p->to)
			continue;
		for (int i = 0; i < count; i++)
			if (day >= from[i] && day <= to[i]) {
				value[i] += listens[k].heard;
				plays_of[i] += is_play(&listens[k]);
			}
	}
	for (int i = 0; i < count; i++) {
		if (value[i] > best) {
			best = value[i];
			chosen = i;
		}
	}
	for (int i = 0; i < count; i++) // what goes on now, once there is something of it
		if (!p->back && p->kind != 'a' && today >= from[i] && today <= to[i] && value[i])
			chosen = i;
	if (count < 2 || !best)
		return;
	begin(days ? L("By days", "По дням") : years ? L("By years", "По годам") : L("By months", "По месяцам"));
	page_open("bars", '[');
	for (int i = 0; i < count; i++)
		page_number(NULL, (long)value[i]);
	page_close();
	page_open("labels", '[');
	for (int i = 0; i < count; i++) {
		int year, month, date;
		day_date(from[i], &year, &month, &date);
		if (p->kind == 'w')
			page_text(NULL, "%s", weekday_name(weekday(from[i]), true));
		else if (days)
			page_text(NULL, "%s", date == 1 || date % 5 == 0 ? say("%d", date) : "");
		else if (years)
			page_text(NULL, "%d", year);
		else
			page_text(NULL, "%s", count <= 12 ? (russian ? say("%.2s", month_name(month, true)) : say("%.1s", month_name(month, true))) : month % 3 == 0 ? say("%d.%02d", month + 1, year % 100) : "");
	}
	page_close();
	page_open("says", '[');
	for (int i = 0; i < count; i++) {
		int year, month, date;
		day_date(from[i], &year, &month, &date);
		// On one line, or the bars would jump about as they are looked through.
		const char *which = p->kind == 'w' ? say("%s, %s", weekday_name(weekday(from[i]), true), date_of(from[i])) : days ? date_of(from[i]) : years ? say("%d", year) : p->kind == 'y' ? month_name(month, true) : say("%s %d", month_name(month, true), year);
		if (from[i] > today)
			page_text(NULL, L("%s: still to come", "%s: ещё впереди"), which);
		else if (!value[i])
			page_text(NULL, L("%s: silence", "%s: тишина"), which);
		else if (plays_of[i] && (p->kind != 'a' || years))
			page_text(NULL, "%s: %s" DOT "%s", which, span(value[i]), many(plays_of[i], "track|tracks", "трек|трека|треков"));
		else
			page_text(NULL, "%s: %s", which, span(value[i]));
	}
	page_close();
	page_number("chosen", chosen);
	end();
}

static const char *compared(const period_t *p, uint32_t heard) {
	if (p->kind == 'a')
		return say(L("Since %s", "С %s"), date_long(first_day));
	period_t was = period_of(p->kind, p->back + 1);
	if (first_day > was.from)
		return NULL;
	if (!p->back && was.to > was.from + today - p->from) // as far as this one has got
		was.to = was.from + today - p->from;
	uint32_t before = heard_in(was.from, was.to);
	if (!heard && before < 600)
		return NULL; // the first hours of a year: nothing is not to be measured with nothing
	const char *than = p->kind == 'w' ? L("the week before", "неделей раньше") : p->kind == 'm' ? L("the month before", "месяцем раньше") : L("the year before", "годом раньше");
	uint32_t by = heard > before ? heard - before : before - heard;
	if (by < 600 || by * 20 < before)
		return say(L("As much as %s", "Столько же, сколько %s"), than);
	return heard > before ? say(L("%s more than %s", "На %s больше, чем %s"), span(by), than) : say(L("%s less than %s", "На %s меньше, чем %s"), span(by), than);
}

typedef struct {
	const char *en, *ru, *why_en, *why_ru;
	long have, need;
	bool time; // have and need are seconds
} award_t;
static int awards_make(award_t *out);

// Artists nobody had heard here before the period began.
static int *new_artists(const period_t *p, int *count) {
	*count = 0;
	if (first_day > p->from - 7)
		return NULL; // the log is too young to know
	int all, *order = ranking(&artists, false, &all);
	for (int i = 0; order && i < all; i++)
		if (artists.at[order[i]].first && day_of(artists.at[order[i]].first) >= p->from)
			order[(*count)++] = order[i];
	return order;
}

static int *forgotten(int *count) {
	count_period(first_day, today);
	int all, *order = ranking(&tracks, true, &all);
	*count = 0;
	for (int i = 0; order && i < all; i++) {
		const name_t *of = &tracks.at[order[i]];
		if (of->plays >= 3 && of->last && day_of(of->last) < today - 60 && on_card(order[i]))
			order[(*count)++] = order[i];
	}
	return order;
}

static const char *service_name(const char *id) {
	static const char *const NAME[][3] = {{"yandex", "Yandex Music", "Яндекс Музыка"}, {"zvuk", "Zvuk", "Звук"}, {"tidal", "TIDAL", "TIDAL"}, {"qobuz", "Qobuz", "Qobuz"}, {"subsonic", "Subsonic", "Subsonic"}, {"spotify", "Spotify", "Spotify"}};
	for (size_t i = 0; i < sizeof(NAME) / sizeof(NAME[0]); i++)
		if (!strcmp(id, NAME[i][0]))
			return L(NAME[i][1], NAME[i][2]);
	return id;
}

static void main_page(const period_t *p) {
	if (p->back)
		page_text("title", "%s", period_name(p));
	else {
		static const char KIND[] = "wmya";
		page_open("tabs", '[');
		for (int i = 0; i < 4; i++) {
			page_open(NULL, '{');
			page_text("title", "%s", ((const char *[]){L("Week", "Неделя"), L("Month", "Месяц"), L("Year", "Год"), L("All", "Всё")})[i]);
			page_text("open", "p:%c:0", KIND[i]);
			page_flag("chosen", KIND[i] == p->kind);
			page_close();
		}
		page_close();
	}
	count_period(p->from, p->to);
	page_open("items", '[');
	uint32_t heard = heard_in(p->from, p->to), from_kind[FROM_KINDS] = {0};
	long played = 0;
	for (int i = 0; i < listens_count; i++)
		if (listens[i].day >= p->from && listens[i].day <= p->to) {
			from_kind[listens[i].from] += listens[i].heard;
			played += is_play(&listens[i]);
		}
	int names, *order = ranking(&artists, false, &names);
	free(order);
	const char *note = compared(p, heard), *amount = played ? say("%s" DOT "%s", many(played, "track|tracks", "трек|трека|треков"), many(names, "artist|artists", "исполнитель|исполнителя|исполнителей")) : NULL;
	big(p->kind == 'a' ? L("Listened to", "Всего прослушано") : period_name(p), heard ? span(heard) : L("Silence", "Тишина"), note && amount ? say("%s\n%s", amount, note) : amount ? amount : note);
	bars_part(p);
	top_part(ARTISTS, L("Artists", "Исполнители"), L("All artists", "Все исполнители"), "artists", p);
	top_part(ALBUMS, L("Albums", "Альбомы"), L("All albums", "Все альбомы"), "albums", p);
	top_part(TRACKS, L("Tracks", "Треки"), L("All tracks", "Все треки"), "tracks", p);
	if (heard >= 3600)
		hours_part(p);

	heading(L("What else there is", "Что ещё интересного"));
	if (played >= 10)
		line(L("Your portrait", "Ваш портрет"), L("What kind of listener you are", "Какой вы слушатель"), NULL, period_open("facts", p));
	int met;
	order = new_artists(p, &met);
	if (met)
		line(L("Discoveries", "Открытия"), L("Heard here for the first time", "Впервые зазвучали у вас"), say("%d", met), period_open("new", p));
	free(order);
	if (!p->back) {
		order = forgotten(&met);
		if (met)
			line(L("Not heard for a long time", "Давно не звучало"), L("Favourites you have not come back to", "Любимое, к которому вы не возвращались"), say("%d", met), "forgotten");
		free(order);
		if (first_day < today - 25)
			line(L("On this day", "В этот день"), L("What was on a month, a year ago", "Что играло месяц и год назад"), NULL, "today");
		line(L("Records", "Рекорды"), L("The longest day, the longest run", "Самый долгий день и самая долгая серия"), NULL, "records");
		award_t awards[32];
		int all = awards_make(awards), got = 0;
		for (int i = 0; i < all; i++)
			got += awards[i].have >= awards[i].need;
		line(L("Achievements", "Достижения"), NULL, say(L("%d of %d", "%d из %d"), got, all), "awards");
		int year, month, date, year_first;
		day_date(today, &year, &month, &date);
		day_date(first_day, &year_first, &month, &date);
		for (int back = 0; back < 5 && year - back >= year_first; back++)
			if (heard_in(day_from(year - back, 0, 1), day_from(year - back + 1, 0, 1) - 1))
				line(say(L("%d in review", "Итоги %d года"), year - back), NULL, NULL, say("review:%d", year - back));
	}
	if (p->kind != 'a') {
		period_t was = period_of(p->kind, p->back + 1);
		if (first_day <= was.to)
			line(p->kind == 'w' ? L("The week before", "Неделей раньше") : p->kind == 'm' ? L("The month before", "Месяцем раньше") : L("The year before", "Годом раньше"), period_name(&was), NULL, period_open("p", &was));
	}
	// Where from, when there is more than one place.
	int places = 0;
	for (int i = 0; i < FROM_KINDS; i++)
		places += from_kind[i] > 0;
	if (places > 1) {
		heading(L("Where it came from", "Откуда звучало"));
		static const char *const EN[] = {"Memory card", "", "Audiobooks", "Podcasts", "Radio"}, *const RU[] = {"Карта памяти", "", "Аудиокниги", "Подкасты", "Радио"};
		for (int i = 0; i < FROM_KINDS; i++)
			if (from_kind[i] && i != FROM_SERVICE)
				shared(L(EN[i], RU[i]), span(from_kind[i]), percent(from_kind[i], heard), from_kind[i], heard);
			else if (from_kind[i]) { // each by its own name
				count_period(p->from, p->to); // other lines have counted since
				int count, *order = ranking(&services, false, &count);
				for (int k = 0; k < count; k++)
					shared(service_name(services.at[order[k]].name), span(services.at[order[k]].heard), percent(services.at[order[k]].heard, heard), services.at[order[k]].heard, heard);
				free(order);
			}
	}
	page_close();
}

// ---------------------------------------------------------------------------
// the portrait
// ---------------------------------------------------------------------------

typedef struct {
	uint32_t music, night, dawn, hires, known_quality, quality[QUALITY_KINDS], top, fresh, of_decade[30], dated;
	long plays, finished, begun, repeats, follow, pairs, different;
	int top_artist, genres, sittings, often; // so many plays of a track are a lot for the period
	uint32_t sitting_all;
	bool fresh_known;
} portrait_t;

static portrait_t portrait_of(const period_t *p) {
	portrait_t of = {.top_artist = -1, .often = p->kind == 'w' ? 3 : p->kind == 'm' ? 6 : 20};
	count_period(p->from, p->to);
	of.fresh_known = first_day <= p->from - 7;
	uint32_t until = 0;
	int before = -1;
	for (int i = 0; i < listens_count; i++) {
		const listen_t *one = &listens[i];
		if (one->day < p->from || one->day > p->to || !is_music(one))
			continue;
		const track_t *t = &track[one->track];
		of.music += one->heard;
		of.night += one->hour >= 22 || one->hour < 5 ? one->heard : 0;
		of.dawn += one->hour >= 5 && one->hour < 9 ? one->heard : 0;
		of.quality[one->quality] += one->heard;
		if (t->year) {
			int decade = (t->year - 1800) / 10;
			if (decade >= 0 && decade < 30) {
				of.of_decade[decade] += one->heard;
				of.dated += one->heard;
			}
		}
		if (!one->guess && t->length) {
			of.begun++;
			of.finished += one->heard * 10 >= t->length * 9;
		}
		if (is_play(one)) {
			of.plays++;
			if (before >= 0) {
				of.pairs++;
				of.follow += track[before].album >= 0 && track[before].album == t->album && before != one->track;
			}
			before = one->track;
			of.repeats += tracks.at[one->track].plays >= of.often;
		}
		if (one->when > until + SESSION_GAP)
			of.sittings++;
		until = one->when + one->heard;
		of.sitting_all += one->heard;
		if (of.fresh_known && t->artist >= 0 && day_of(artists.at[t->artist].first) >= p->from)
			of.fresh += one->heard;
	}
	of.known_quality = of.quality[QUALITY_LOSSY] + of.quality[QUALITY_CD] + of.quality[QUALITY_HIRES];
	of.hires = of.quality[QUALITY_HIRES];
	int count, *order = ranking(&artists, false, &count);
	if (count) {
		of.top_artist = order[0];
		of.top = artists.at[order[0]].heard;
	}
	free(order);
	order = ranking(&genres, false, &count);
	of.genres = count;
	free(order);
	order = ranking(&tracks, true, &count);
	of.different = count;
	free(order);
	return of;
}

static long part_of(uint32_t part, uint32_t whole) { return whole ? (long)((uint64_t)part * 100 / whole) : 0; }

typedef struct {
	const char *name, *why;
	long score;
} kind_t;

// Who that is: every trait has a weight of its own, and the strongest one names it.
static int kinds_of(const portrait_t *of, kind_t *out) {
	int n = 0;
	long fresh = part_of(of->fresh, of->music), top = part_of(of->top, of->music), night = part_of(of->night, of->music), dawn = part_of(of->dawn, of->music);
	long hires = part_of(of->hires, of->known_quality), follow = of->pairs ? of->follow * 100 / of->pairs : 0, repeats = of->plays ? of->repeats * 100 / of->plays : 0;
	long sitting = of->sittings ? (long)(of->sitting_all / (uint32_t)of->sittings) : 0;
	int decade = 0, decades = 0;
	for (int i = 0; i < 30; i++) {
		decade = of->of_decade[i] > of->of_decade[decade] ? i : decade;
		decades += part_of(of->of_decade[i], of->dated) >= 8;
	}
	if (fresh >= 20)
		out[n++] = (kind_t){L("Explorer", "Первооткрыватель"), say(L("%ld%% of the time went to artists you had never played here before.", "%ld %% времени ушло на исполнителей, которых вы раньше здесь не включали."), fresh), fresh * 5 / 2};
	if (top >= 20 && of->top_artist >= 0)
		out[n++] = (kind_t){L("Devoted fan", "Преданный поклонник"), say(L("%ld%% of all your music is %s.", "%ld %% всей вашей музыки — это %s."), top, artists.at[of->top_artist].name), top * 5 / 2};
	if (follow >= 50)
		out[n++] = (kind_t){L("Album person", "Ценитель альбомов"), say(L("In %ld%% of cases the next track is from the same album: you listen as it was meant to be heard.", "В %ld %% случаев следующий трек — с того же альбома: вы слушаете так, как задумал автор."), follow), follow};
	if (night >= 35)
		out[n++] = (kind_t){L("Night owl", "Ночная сова"), say(L("%ld%% of your music sounds after ten in the evening.", "%ld %% музыки звучит после десяти вечера."), night), night * 17 / 10};
	if (dawn >= 30)
		out[n++] = (kind_t){L("Early bird", "Ранняя пташка"), say(L("%ld%% of your music sounds before nine in the morning.", "%ld %% музыки звучит до девяти утра."), dawn), dawn * 2};
	if (sitting >= 5400)
		out[n++] = (kind_t){L("Marathon runner", "Марафонец"), say(L("Once you put the headphones on, it is for %s on average.", "Если наушники надеты, то в среднем на %s."), span((uint32_t)sitting)), sitting / 108 > 100 ? 100 : sitting / 108};
	if (repeats >= 45)
		out[n++] = (kind_t){L("On repeat", "Мастер повторов"), say(L("%ld%% of plays are tracks you put on %d times or more.", "%ld %% прослушиваний — это треки, которые звучали %d раз и больше."), repeats, of->often), repeats * 9 / 10};
	if (hires >= 50)
		out[n++] = (kind_t){L("Audiophile", "Аудиофил"), say(L("%ld%% of the time is Hi-Res: better than a CD.", "%ld %% времени — Hi-Res, качество выше компакт-диска."), hires), hires * 9 / 10};
	if (decades >= 4)
		out[n++] = (kind_t){L("Time traveller", "Путешественник во времени"), say(L("Music of %d different decades, and none of them by chance.", "Музыка %d разных десятилетий, и ни одно не случайно."), decades), 40 + decades * 6};
	if (of->genres >= 8)
		out[n++] = (kind_t){L("Omnivore", "Всеядный меломан"), say(L("%d genres, and room for more.", "%d жанров, и это явно не предел."), of->genres), 40 + of->genres * 2};
	out[n++] = (kind_t){L("Music lover", "Меломан"), say(L("%s and %s: a bit of everything, and that is a character too.", "%s и %s: всего понемногу, и это тоже характер."), many(of->different, "track", "трек|трека|треков"), span(of->music)), 1};
	for (int i = 1; i < n; i++)
		for (int k = i; k > 0 && out[k].score > out[k - 1].score; k--) {
			kind_t swap = out[k];
			out[k] = out[k - 1];
			out[k - 1] = swap;
		}
	return n;
}

// What else could have been done in that time.
static const char *instead(uint32_t seconds) {
	static const struct {
		uint32_t seconds;
		const char *en, *ru;
	} THING[] = {
		{43 * 60, "play “The Dark Side of the Moon” from beginning to end %s", "дослушать «The Dark Side of the Moon» от начала до конца %s"},
		{7236, "run a marathon at the pace of the world record %s", "пробежать марафон в темпе мирового рекорда %s"},
		{8 * 3600 + 1800, "fly from Moscow to Vladivostok %s", "долететь из Москвы до Владивостока %s"},
		{40920, "watch the whole of “The Lord of the Rings”, the long version, %s", "пересмотреть всего «Властелина колец» в полной версии %s"},
		{76 * 3600, "fly to the Moon the way Apollo 11 did %s", "долететь до Луны, как «Аполлон-11», %s"},
		{145 * 3600, "go the whole Trans-Siberian by train %s", "проехать весь Транссиб на поезде %s"},
		{80u * 86400, "go round the world as Phileas Fogg did %s", "обогнуть Землю, как Филеас Фогг, %s"},
	};
	int best = -1;
	for (size_t i = 0; i < sizeof(THING) / sizeof(THING[0]); i++)
		if (seconds >= THING[i].seconds)
			best = (int)i;
	if (best < 0)
		return NULL;
	long n = (long)(seconds / THING[best].seconds);
	return say(L(THING[best].en, THING[best].ru), n == 1 ? L("once", "один раз") : times(n));
}

static void facts_page(const period_t *p) {
	portrait_t of = portrait_of(p);
	kind_t kinds[16];
	int count = kinds_of(&of, kinds);
	page_text("title", "%s", L("Your portrait", "Ваш портрет"));
	page_text("text", "%s", period_name(p));
	page_open("items", '[');
	big(L("You are", "Вы"), kinds[0].name, kinds[0].why);
	if (count > 2) {
		heading(L("And a little of", "А ещё немного"));
		for (int i = 1; i < count - 1 && i < 4; i++)
			line(kinds[i].name, kinds[i].why, NULL, NULL);
	}
	heading(L("In numbers", "В цифрах"));
	if (of.begun >= 5)
		shared(L("You listen to the end", "Дослушиваете до конца"), L("The rest you switch over", "Остальное переключаете раньше"), percent(of.finished, of.begun), of.finished, of.begun);
	if (of.plays)
		shared(L("Variety", "Разнообразие"), say(L("%s, %ld of them different", "%s, из них разных — %ld"), plays(of.plays), of.different), percent(of.different, of.plays), of.different, of.plays);
	if (of.fresh_known && of.fresh)
		shared(L("New names", "Новые имена"), L("Time given to artists met in this period", "Время, отданное исполнителям, которых вы встретили за это время"), percent(of.fresh, of.music), of.fresh, of.music);
	if (of.known_quality) {
		heading(L("How it sounded", "Как это звучало"));
		static const char *const EN[] = {"", "Lossy", "CD quality", "Hi-Res and DSD"}, *const RU[] = {"", "С потерями", "Качество CD", "Hi-Res и DSD"};
		for (int i = QUALITY_HIRES; i > QUALITY_UNKNOWN; i--)
			if (of.quality[i])
				shared(L(EN[i], RU[i]), NULL, percent(of.quality[i], of.known_quality), of.quality[i], of.known_quality);
	}
	int first = -1, last = -1, best = 0;
	for (int i = 0; i < 30; i++)
		if (of.of_decade[i]) {
			first = first < 0 ? i : first;
			last = i;
			best = of.of_decade[i] > of.of_decade[best] ? i : best;
		}
	if (first >= 0 && last > first) {
		heading(L("Which years it is from", "Из каких лет музыка"));
		begin(say(L("Your decade is the %ds", "Ваше десятилетие — %d-е"), 1800 + best * 10));
		page_open("bars", '[');
		for (int i = first; i <= last; i++)
			page_number(NULL, (long)of.of_decade[i]);
		page_close();
		page_open("labels", '[');
		for (int i = first; i <= last; i++)
			page_text(NULL, "%02d", i % 10 * 10);
		page_close();
		page_open("says", '[');
		for (int i = first; i <= last; i++)
			page_text(NULL, L("%ds: %s", "%d-е: %s"), 1800 + i * 10, percent(of.of_decade[i], of.dated));
		page_close();
		page_number("chosen", best - first);
		end();
	}
	int many_genres, *order = ranking(&genres, false, &many_genres);
	if (many_genres > 1) {
		heading(L("Genres", "Жанры"));
		for (int i = 0; i < many_genres && i < 6; i++)
			shared(genres.at[order[i]].name, NULL, percent(genres.at[order[i]].heard, of.music), genres.at[order[i]].heard, genres.at[order[0]].heard);
	}
	free(order);
	const char *other = instead(of.music);
	if (other) {
		heading(L("By the way", "Кстати"));
		line(say(L("In that time you could", "За это время можно было")), other, NULL, NULL);
	}
	page_close();
}

// ---------------------------------------------------------------------------
// one artist, one album
// ---------------------------------------------------------------------------

static void one_page(top_t of, const char *key) {
	names_t *all = top_names(of);
	int id = -1;
	for (int i = 0; i < all->count && id < 0; i++)
		id = strcmp(all->at[i].key, key) ? -1 : i;
	if (id < 0)
		return;
	count_period(first_day, today);
	const name_t *is = &all->at[id];
	page_text("title", "%s", is->name);
	page_open("items", '[');
	const char *since = is->first ? say(L("First heard on %s, last on %s", "Впервые %s, в последний раз %s"), date_long(day_of(is->first)), date_long(day_of(is->last))) : NULL;
	big(of == ALBUMS ? artist_of(is->track) : L("Listened to", "Прослушано"), span(is->heard_ever), is->plays_ever ? say("%s\n%s", plays(is->plays_ever), since ? since : "") : since);

	// Twelve months of it.
	int y, m, d;
	day_date(today, &y, &m, &d);
	uint32_t value[12] = {0}, sum = 0;
	int from[13];
	for (int i = 0; i <= 12; i++)
		from[i] = day_from(y, m - 11 + i, 1);
	for (int i = 0; i < listens_count; i++) {
		const track_t *t = &track[listens[i].track];
		if ((of == ARTISTS ? t->artist : t->album) != id || !is_music(&listens[i]))
			continue;
		for (int k = 0; k < 12; k++)
			if (listens[i].day >= from[k] && listens[i].day < from[k + 1]) {
				value[k] += listens[i].heard;
				sum += listens[i].heard;
			}
	}
	int months = 0;
	for (int k = 0; k < 12; k++)
		months += value[k] > 0;
	if (sum && months > 1) {
		int best = 0;
		begin(L("In the last twelve months", "За последние двенадцать месяцев"));
		page_open("bars", '[');
		for (int k = 0; k < 12; k++) {
			page_number(NULL, (long)value[k]);
			best = value[k] > value[best] ? k : best;
		}
		page_close();
		page_open("labels", '[');
		for (int k = 0; k < 12; k++) {
			day_date(from[k], &y, &m, &d);
			page_text(NULL, "%s", russian ? say("%.2s", month_name(m, true)) : say("%.1s", month_name(m, true)));
		}
		page_close();
		page_open("says", '[');
		for (int k = 0; k < 12; k++) {
			day_date(from[k], &y, &m, &d);
			page_text(NULL, "%s %d: %s", month_name(m, true), y, value[k] ? span(value[k]) : L("silence", "тишина"));
		}
		page_close();
		page_number("chosen", best);
		end();
	}

	int count, *order = ranking(&tracks, false, &count), n = 0;
	for (int i = 0; i < count; i++)
		if ((of == ARTISTS ? track[order[i]].artist : track[order[i]].album) == id)
			order[n++] = order[i];
	if (n) {
		heading(L("Tracks", "Треки"));
		if (n > 1)
			play_all(L("Play them all", "Включить все"), NULL, order, n);
		for (int i = 0; i < n && i < 50; i++) {
			int album = track[order[i]].album;
			track_line(order[i], of == ARTISTS && album >= 0 ? albums.at[album].name : NULL, tracks.at[order[i]].plays ? times(tracks.at[order[i]].plays) : span(tracks.at[order[i]].heard));
		}
	}
	free(order);
	page_close();
}

// ---------------------------------------------------------------------------
// what is new, what is forgotten, what was on this day
// ---------------------------------------------------------------------------

static void new_page(const period_t *p) {
	count_period(p->from, p->to);
	int count, *order = new_artists(p, &count);
	page_text("title", "%s", L("Discoveries", "Открытия"));
	page_text("text", L("%s. Artists you had never played here before.", "%s. Исполнители, которых вы раньше здесь не включали."), period_name(p));
	page_open("items", '[');
	for (int i = 0; i < count && i < LIST_MOST; i++) {
		const name_t *of = &artists.at[order[i]];
		begin(of->name);
		page_text("note", L("Since %s", "С %s") , date_of(day_of(of->first)));
		page_text("value", "%s", span(of->heard));
		cover(of->track);
		page_text("open", "artist=%s", of->key);
		end();
	}
	page_close();
	free(order);
}

static void forgotten_page(void) {
	int count, *order = forgotten(&count);
	page_text("title", "%s", L("Not heard for a long time", "Давно не звучало"));
	page_text("text", "%s", L("You played these again and again, and then not once in two months or more.", "Вы включали это снова и снова, а потом больше двух месяцев ни разу."));
	page_open("items", '[');
	if (count > 1)
		play_all(L("Play them all", "Включить все"), NULL, order, count);
	for (int i = 0; i < count && i < LIST_MOST; i++) {
		const name_t *of = &tracks.at[order[i]];
		track_line(order[i], say("%s" DOT "%s", artist_of(order[i]), date_long(day_of(of->last))), times(of->plays));
	}
	page_close();
	free(order);
}

static void today_page(void) {
	static const struct {
		int months;
		const char *en, *ru;
	} BACK[] = {{1, "A month ago", "Месяц назад"}, {3, "Three months ago", "Три месяца назад"}, {6, "Half a year ago", "Полгода назад"}, {12, "A year ago", "Год назад"}, {24, "Two years ago", "Два года назад"}, {36, "Three years ago", "Три года назад"}, {60, "Five years ago", "Пять лет назад"}};
	int y, m, d;
	day_date(today, &y, &m, &d);
	page_text("title", "%s", L("On this day", "В этот день"));
	page_open("items", '[');
	bool any = false;
	for (size_t i = 0; i < sizeof(BACK) / sizeof(BACK[0]); i++) {
		int day = day_from(y, m - BACK[i].months, d), found = -1;
		for (int off = 0; off <= 6 && found < 0; off++) { // that day, or the nearest one
			int near = day + (off % 2 ? off / 2 + 1 : -off / 2);
			if (heard_in(near, near) >= 600)
				found = near;
		}
		if (found < first_day || found < 0)
			continue;
		count_period(found, found);
		int count, *order = ranking(&tracks, true, &count);
		if (count) {
			any = true;
			heading(say("%s, %s", L(BACK[i].en, BACK[i].ru), date_long(found)));
			if (count > 1)
				play_all(L("Play that day again", "Повторить тот день"), say("%s" DOT "%s", span(heard_in(found, found)), many(count, "track|tracks", "трек|трека|треков")), order, count);
			for (int k = 0; k < count && k < 4; k++)
				track_line(order[k], artist_of(order[k]), tracks.at[order[k]].plays > 1 ? times(tracks.at[order[k]].plays) : NULL);
		}
		free(order);
	}
	if (!any)
		line(L("It was quiet around this day", "В эти дни было тихо"), NULL, NULL, NULL);
	page_close();
}

// ---------------------------------------------------------------------------
// records and achievements
// ---------------------------------------------------------------------------

typedef struct {
	int best_day, run, run_end, now, days; // the longest run of days, the one that goes on
	uint32_t best_heard, sitting, sitting_when;
	int most_tracks, most_tracks_day, repeat, repeat_track, repeat_day;
	int oldest; // a track of the oldest year
} records_t;

static records_t records_of(int from, int to) {
	records_t of = {.best_day = -1, .most_tracks_day = -1, .repeat_track = -1, .oldest = -1};
	int days = to - from + 1;
	if (days <= 0 || days > 40000)
		return of;
	uint32_t *heard = calloc((size_t)days, sizeof(*heard)), start = 0, until = 0, sum = 0;
	int *played = calloc((size_t)days, sizeof(*played)), *seen = calloc((size_t)tracks.count + 1, sizeof(*seen));
	int day = -1;
	for (int i = 0; heard && played && seen && i < listens_count; i++) {
		const listen_t *one = &listens[i];
		if (one->day < from || one->day > to)
			continue;
		heard[one->day - from] += one->heard;
		played[one->day - from] += is_play(one);
		if (one->day != day) {
			day = one->day;
			memset(seen, 0, (size_t)tracks.count * sizeof(*seen));
		}
		if (is_play(one) && ++seen[one->track] > of.repeat) {
			of.repeat = seen[one->track];
			of.repeat_track = one->track;
			of.repeat_day = day;
		}
		if (one->when > until + SESSION_GAP) {
			start = one->when;
			sum = 0;
		}
		sum += one->heard;
		until = one->when + one->heard;
		if (sum > of.sitting) {
			of.sitting = sum;
			of.sitting_when = start;
		}
		int year = track[one->track].year;
		if (year && is_play(one) && (of.oldest < 0 || year < track[of.oldest].year))
			of.oldest = one->track;
	}
	int run = 0;
	for (int i = 0; heard && played && i < days; i++) {
		if (heard[i] > of.best_heard) {
			of.best_heard = heard[i];
			of.best_day = from + i;
		}
		if (played[i] > of.most_tracks) {
			of.most_tracks = played[i];
			of.most_tracks_day = from + i;
		}
		run = heard[i] >= 60 ? run + 1 : 0;
		of.days += heard[i] >= 60;
		if (run > of.run) {
			of.run = run;
			of.run_end = from + i;
		}
	}
	// Today may still be silent: yesterday's run is not over yet.
	of.now = run ? run : 0;
	if (!run && days > 1 && heard)
		for (int i = days - 2; i >= 0 && heard[i] >= 60; i--)
			of.now++;
	free(heard);
	free(played);
	free(seen);
	return of;
}

static const char *range_year(int from, int to) {
	int y, m, d;
	day_date(to, &y, &m, &d);
	return say(L("%s, %d", "%s %d"), range_of(from, to), y);
}

static const char *days_long(long n) { return many(n, "day|days", "день|дня|дней"); }

static void records_page(void) {
	records_t of = records_of(first_day, today);
	page_text("title", "%s", L("Records", "Рекорды"));
	page_open("items", '[');
	if (of.now > 1)
		big(L("In a row up to today", "Подряд до сегодняшнего дня"), days_long(of.now), of.now >= of.run ? L("This is your longest run. Do not stop.", "Это ваша самая длинная серия. Не останавливайтесь.") : say(L("The longest one was %s", "Самая длинная была %s"), days_long(of.run)));
	heading(L("The most", "Самое-самое"));
	if (of.best_day >= 0)
		line(L("The longest day", "Самый долгий день"), date_long(of.best_day), span(of.best_heard), NULL);
	if (of.sitting)
		line(L("Without a break", "Без перерыва"), date_long(day_of(of.sitting_when)), span(of.sitting), NULL);
	if (of.run > 1)
		line(L("Days in a row", "Дней подряд"), range_year(of.run_end - of.run + 1, of.run_end), say("%d", of.run), NULL);
	if (of.most_tracks > 1)
		line(L("Tracks in a day", "Треков за день"), date_long(of.most_tracks_day), say("%d", of.most_tracks), NULL);
	if (of.repeat > 1)
		line(L("One track in a day", "Один трек за день"), say("%s" DOT "%s", tracks.at[of.repeat_track].name, date_long(of.repeat_day)), times(of.repeat), NULL);
	if (of.oldest >= 0)
		line(L("The oldest music", "Самая старая музыка"), say("%s" DOT "%s", tracks.at[of.oldest].name, artist_of(of.oldest)), say("%d", track[of.oldest].year), NULL);
	heading(L("All together", "Всего"));
	line(L("Days with music", "Дней с музыкой"), say(L("Since %s", "С %s"), date_long(first_day)), say("%d", of.days), NULL);
	int heard = 0, on = atoi(getenv("SONIX_TRACKS") ? getenv("SONIX_TRACKS") : "0");
	for (int i = 0; i < tracks.count; i++)
		heard += track[i].from == FROM_CARD && tracks.at[i].plays_ever > 0;
	if (on > 0 && heard > 0) {
		heard = heard > on ? on : heard;
		shared(L("Of the music on the card", "Из музыки на карте"), say(L("%d of %s heard", "Звучало %d из %s"), heard, many(on, "track|tracks", "трека|треков|треков")), percent(heard, on), heard, on);
	}
	page_close();
}

static int awards_make(award_t *out) {
	long played = 0, night = 0, dawn = 0, albums_whole = 0, artist_most = 0, decades = 0;
	uint32_t music = 0, hires = 0;
	bool decade[40] = {false};
	int before = -1, row = 0;
	records_t of = records_of(first_day, today);
	for (int i = 0; i < listens_count; i++) {
		const listen_t *one = &listens[i];
		if (!is_music(one))
			continue;
		const track_t *t = &track[one->track];
		music += one->heard;
		hires += one->quality == QUALITY_HIRES ? one->heard : 0;
		if (!is_play(one))
			continue;
		played++;
		night += one->day >= 0 && one->hour >= 2 && one->hour < 5;
		dawn += one->hour >= 5 && one->hour < 8;
		if (t->year >= 1700 && t->year < 2100)
			decade[(t->year - 1700) / 10] = true;
		row = t->album >= 0 && t->album == before ? row + 1 : 1;
		albums_whole += row == 6; // six in a row are an album, and not a swing by
		before = t->album;
	}
	for (int i = 0; i < 40; i++)
		decades += decade[i];
	for (int i = 0; i < artists.count; i++)
		artist_most = artists.at[i].plays_ever > artist_most ? artists.at[i].plays_ever : artist_most;
	award_t made[] = {
		{"The first hundred", "Первая сотня", "A hundred tracks heard", "Сто прослушанных треков", played, 100, false},
		{"A thousand and one", "Тысяча и один", "A thousand tracks, and one more", "Тысяча треков и ещё один", played, 1001, false},
		{"Ten thousand", "Десять тысяч", "Ten thousand tracks heard", "Десять тысяч прослушанных треков", played, 10000, false},
		{"Round the clock", "Круглые сутки", "Twenty-four hours of music", "Двадцать четыре часа музыки", music, 86400, true},
		{"A hundred hours", "Сто часов", "A hundred hours of music", "Сто часов музыки", music, 360000, true},
		{"A thousand hours", "Тысяча часов", "A thousand hours of music", "Тысяча часов музыки", music, 3600000, true},
		{"A week without silence", "Неделя без тишины", "Music for seven days in a row", "Семь дней подряд с музыкой", of.run, 7, false},
		{"A habit", "Привычка", "Music for thirty days in a row", "Тридцать дней подряд с музыкой", of.run, 30, false},
		{"A way of life", "Образ жизни", "Music for a hundred days in a row", "Сто дней подряд с музыкой", of.run, 100, false},
		{"Night shift", "Ночная смена", "Ten tracks between two and five at night", "Десять треков между двумя и пятью ночи", night, 10, false},
		{"Before the alarm", "Раньше будильника", "Twenty tracks before eight in the morning", "Двадцать треков до восьми утра", dawn, 20, false},
		{"Fifty names", "Полсотни имён", "Fifty different artists", "Пятьдесят разных исполнителей", artists.count, 50, false},
		{"Five hundred names", "Пять сотен имён", "Five hundred different artists", "Пятьсот разных исполнителей", artists.count, 500, false},
		{"Cover to cover", "От корки до корки", "Ten albums without skipping about", "Десять альбомов подряд, без прыжков", albums_whole, 10, false},
		{"Once more", "Ещё разок", "One track ten times in a day", "Один трек десять раз за день", of.repeat, 10, false},
		{"True love", "Однолюб", "One artist a hundred times", "Один исполнитель сто раз", artist_most, 100, false},
		{"Pure sound", "Чистый звук", "Ten hours of Hi-Res", "Десять часов Hi-Res", hires, 36000, true},
		{"Time machine", "Машина времени", "Music of six decades", "Музыка шести десятилетий", decades, 6, false},
		{"Marathon", "Марафон", "Six hours in one day", "Шесть часов за один день", of.best_heard, 21600, true},
		{"Omnivore", "Всеядность", "Fifteen different genres", "Пятнадцать разных жанров", genres.count, 15, false},
	};
	memcpy(out, made, sizeof(made));
	return (int)(sizeof(made) / sizeof(made[0]));
}

static int by_close(const void *a, const void *b) {
	const award_t *x = a, *y = b;
	double left = (double)x->have / (double)x->need, right = (double)y->have / (double)y->need;
	return left == right ? 0 : left < right ? 1 : -1;
}

static void awards_page(void) {
	award_t all[32];
	int count = awards_make(all), got = 0;
	qsort(all, (size_t)count, sizeof(all[0]), by_close);
	while (got < count && all[got].have >= all[got].need)
		got++;
	page_text("title", "%s", L("Achievements", "Достижения"));
	page_open("items", '[');
	if (got < count)
		heading(L("Still to come", "Ещё впереди"));
	for (int i = got; i < count; i++)
		shared(L(all[i].en, all[i].ru), L(all[i].why_en, all[i].why_ru), all[i].time ? say(L("%ld of %ld h", "%ld из %ld ч"), all[i].have / 3600, all[i].need / 3600) : say(L("%ld of %ld", "%ld из %ld"), all[i].have, all[i].need), all[i].have, all[i].need);
	if (got)
		heading(say(L("Got: %d of %d", "Получено: %d из %d"), got, count));
	for (int i = got - 1; i >= 0; i--)
		line(L(all[i].en, all[i].ru), L(all[i].why_en, all[i].why_ru), NULL, NULL);
	page_close();
}

// ---------------------------------------------------------------------------
// the year in review
// ---------------------------------------------------------------------------

static void review_page(int year) {
	period_t p = {'y', 0, day_from(year, 0, 1), day_from(year + 1, 0, 1) - 1};
	int y, m, d;
	day_date(today, &y, &m, &d);
	p.back = y - year;
	portrait_t of = portrait_of(&p);
	records_t best = records_of(p.from, p.to < today ? p.to : today);
	uint32_t heard = heard_in(p.from, p.to);
	page_text("title", L("%d in review", "Итоги %d года"), year);
	if (p.to > today)
		page_text("text", L("The year is not over yet: this is how it stands on %s.", "Год ещё не закончился, это итоги на %s."), date_of(today));
	page_open("items", '[');
	double days = heard / 86400.0;
	big(L("Music, books and stations", "Музыка, книги и радио"), heard ? span(heard) : L("Silence", "Тишина"), days >= 1 ? say(L("That is %d.%d days and nights without a stop. There was music on %s of the year.", "Это %d,%d суток без остановки. Музыка звучала %s в году."), (int)days, (int)(days * 10) % 10, many(best.days, "day|days", "день|дня|дней")) : NULL);
	bars_part(&p);
	int count, *order = ranking(&artists, false, &count);
	if (count) {
		const name_t *top = &artists.at[order[0]];
		heading(L("Artist of the year", "Исполнитель года"));
		begin(top->name);
		page_text("note", "%s" DOT "%s", span(top->heard), times(top->plays));
		cover(top->track);
		page_text("open", "artist=%s", top->key);
		end();
		for (int i = 1; i < count && i < 5; i++)
			line(artists.at[order[i]].name, NULL, span(artists.at[order[i]].heard), say("artist=%s", artists.at[order[i]].key));
	}
	free(order);
	order = ranking(&albums, false, &count);
	if (count) {
		heading(L("Albums of the year", "Альбомы года"));
		for (int i = 0; i < count && i < 5; i++)
			top_line(ALBUMS, order[i], albums.at[order[0]].heard);
	}
	free(order);
	order = ranking(&tracks, true, &count);
	if (count) {
		heading(L("Tracks of the year", "Треки года"));
		if (count > 5)
			play_all(count >= LIST_MOST ? L("Play the hundred of the year", "Включить сотню года") : L("Play them all", "Включить все"), L("From the most played down", "Начиная с самого частого"), order, count);
		for (int i = 0; i < count && i < 5; i++)
			top_line(TRACKS, order[i], 0);
	}
	free(order);

	// Who had each of the seasons.
	static const char *const EN[] = {"Winter", "Spring", "Summer", "Autumn"}, *const RU[] = {"Зима", "Весна", "Лето", "Осень"};
	const char *of_season[4];
	int track_of[4], seasons = 0;
	for (int s = 0; s < 4; s++) {
		uint32_t *sums = calloc((size_t)artists.count + 1, sizeof(*sums));
		int top = -1;
		of_season[s] = NULL;
		for (int i = 0; sums && i < listens_count; i++) {
			const listen_t *one = &listens[i];
			int artist = track[one->track].artist;
			if (one->day < p.from || one->day > p.to || !is_music(one) || artist < 0)
				continue;
			day_date(one->day, &y, &m, &d);
			if ((m + 1) % 12 / 3 != s)
				continue;
			sums[artist] += one->heard;
		}
		// Not the most heard, who may well be the same in all of them, but whose season it was.
		double most = 0;
		for (int i = 0; sums && i < artists.count; i++) {
			double score = artists.at[i].heard ? (double)sums[i] * sums[i] / artists.at[i].heard : 0;
			if (score > most) {
				most = score;
				top = i;
			}
		}
		if (top >= 0 && sums[top] >= 1200) {
			of_season[s] = strdup(say("%s" DOT "%s", artists.at[top].name, span(sums[top])));
			track_of[s] = artists.at[top].track;
			seasons++;
		}
		free(sums);
	}
	if (seasons > 1) {
		heading(L("How the seasons sounded", "Как звучали времена года"));
		for (int s = 0; s < 4; s++)
			if (of_season[s]) {
				begin(L(EN[s], RU[s]));
				page_text("note", "%s", of_season[s]);
				cover(track_of[s]);
				end();
			}
	}
	count_period(p.from, p.to);
	order = new_artists(&p, &count);
	if (count) {
		heading(L("Discovery of the year", "Открытие года"));
		begin(artists.at[order[0]].name);
		page_text("note", L("Since %s, and %s already", "С %s, и уже %s"), date_of(day_of(artists.at[order[0]].first)), span(artists.at[order[0]].heard));
		cover(artists.at[order[0]].track);
		page_text("open", "artist=%s", artists.at[order[0]].key);
		end();
	}
	free(order);
	heading(L("The days of the year", "Дни года"));
	if (best.best_day >= 0)
		line(L("The longest day", "Самый долгий день"), date_of(best.best_day), span(best.best_heard), NULL);
	if (best.run > 1)
		line(L("Days in a row", "Дней подряд"), range_of(best.run_end - best.run + 1, best.run_end), say("%d", best.run), NULL);
	if (best.repeat > 1)
		line(L("On repeat", "На повторе"), say("%s" DOT "%s", tracks.at[best.repeat_track].name, date_of(best.repeat_day)), times(best.repeat), NULL);
	if (of.plays >= 10) {
		kind_t kinds[16];
		kinds_of(&of, kinds);
		big(L("In this year you are", "В этом году вы"), kinds[0].name, kinds[0].why);
	}
	const char *other = instead(of.music);
	if (other)
		line(L("In that time you could", "За это время можно было"), other, NULL, NULL);
	page_close();
}

// ---------------------------------------------------------------------------

int main(int argc, char **argv) {
	const char *open = argc > 1 ? argv[1] : "";
	russian = !strcmp(sonix_language(), "ru");
	page_open(NULL, '{');
	bool any = data_load();
	first_day = -1;
	for (int i = 0; i < listens_count && first_day < 0; i++)
		first_day = listens[i].day;
	time_t now = time(NULL);
	today = day_of(now);
	if (listens_count && listens[listens_count - 1].day > today)
		today = listens[listens_count - 1].day; // the clock has been put back
	if (!any || first_day < 0) {
		const char *folder = getenv("SONIX_LISTENS");
		bool ready = folder && access(say("%s/ready", folder), F_OK) == 0;
		if (ready)
			page_text("text", "%s", L("Nothing here yet. Play some music: a track is counted once it is over or another one is put on.", "Пока пусто. Включите музыку: трек попадает сюда, когда закончится или когда вы включите другой."));
		else
			page_text("text", "%s", L("Taking in what the player remembers…", "Собираю то, что плеер уже помнит…"));
		page_number("refresh", ready ? 60 : 2);
		return page_end();
	}
	char kind = 'w';
	int back = 0;
	char page[16] = "p";
	if (sscanf(open, "%15[a-z]:%c:%d", page, &kind, &back) == 3 && !strcmp(page, "p") && !back)
		sonix_setting_put("tab", kind);
	else if (!open[0])
		kind = (char)sonix_setting("tab", 'w');
	period_t p = period_of(strchr("wmya", kind) ? kind : 'w', back < 0 ? 0 : back);
	if (!strncmp(open, "artist=", 7))
		one_page(ARTISTS, open + 7);
	else if (!strncmp(open, "album=", 6))
		one_page(ALBUMS, open + 6);
	else if (!strncmp(open, "review:", 7))
		review_page(atoi(open + 7));
	else if (!strcmp(open, "forgotten"))
		forgotten_page();
	else if (!strcmp(open, "today"))
		today_page();
	else if (!strcmp(open, "records"))
		records_page();
	else if (!strcmp(open, "awards"))
		awards_page();
	else if (!strcmp(page, "artists"))
		top_page(ARTISTS, &p);
	else if (!strcmp(page, "albums"))
		top_page(ALBUMS, &p);
	else if (!strcmp(page, "tracks"))
		top_page(TRACKS, &p);
	else if (!strcmp(page, "facts"))
		facts_page(&p);
	else if (!strcmp(page, "new"))
		new_page(&p);
	else
		main_page(&p);
	return page_end();
}
