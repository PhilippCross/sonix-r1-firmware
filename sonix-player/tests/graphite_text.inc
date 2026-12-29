// Every page there is outside the settings, and what opens over them -- menus,
// panels, questions -- read by the same rules as the settings (settings_audit):
// no word broken in two, no line cut or standing on another or on a glyph.
// SONIX_UI_TEST_TEXT=1 is the check, =all takes pictures; the size of the text and
// the language are the runner's SONIX_UI_TEST_TEXT_SIZE and SONIX_UI_TEST_LANGUAGE.
#include "src/gui/audio/dacpage.h"
#include "src/gui/audio/metronomepage.h"
#include "src/gui/audio/peqautoeq.h"
#include "src/gui/audio/peqpage.h"
#include "src/gui/audio/peqsettings.h"
#include "src/gui/bluetooth/btreceiverpage.h"
#include "src/gui/ebook/ebookmarkspage.h"
#include "src/gui/library/audiobookextras.h"
#include "src/gui/library/libraryscan.h"
#include "src/gui/library/textview.h"
#include "src/gui/nowplaying/chapters.h"
#include "src/gui/nowplaying/lyricsearch.h"
#include "src/gui/settings/musictiles.h"
#include "src/gui/settings/recoverywizard.h"
#include "src/gui/settings/screensaver.h"
#include "src/gui/settings/timeset.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/powermenu.h"
#include "src/gui/streaming/podcastcard.h"
#include "src/gui/streaming/podcastopml.h"
#include "src/gui/streaming/podcastpage.h"
#include "src/gui/streaming/radiopage.h"
#include "src/gui/streaming/spotifypage.h"

static void text_nothing(void *user) { (void)user; }

static void text_press(const lv_image_dsc_t *glyph) { // a button by the glyph on it, on what is in front
	lv_obj_t *image = find_visible_image(player_sheet_is_open() ? player_screen : lv_screen_active(), glyph);
	if (image)
		lv_obj_send_event(settings_row_of(image), LV_EVENT_CLICKED, NULL);
	else
		printf("text: no such button here\n");
}

static void text_list(const char *title, library_list_t kind) { medialist_open(tr(title), kind, LIBRARY_FILTER_NONE, NULL); }

static void text_lyrics(void) {
	lrclib_record_t *records = calloc(2, sizeof(*records));
	assert(records);
	for (int i = 0; i < 2; i++) {
		snprintf(records[i].track, sizeof(records[i].track), "Time");
		snprintf(records[i].artist, sizeof(records[i].artist), "Pink Floyd");
		snprintf(records[i].album, sizeof(records[i].album), "The Dark Side of the Moon");
		records[i].duration = 60;
		records[i].synced = i == 0;
		records[i].text = strdup("[00:00.00]Ticking away the moments\n[00:02.00]that make up a dull day");
	}
	lyricsearch_open(getenv("SONIX_UI_TEST_TRACK"), records, 2);
}

// Name, and what brings it up. A line that opens something over a page goes after
// the page itself.
#define TEXT_PAGES(X) \
	X(music, switch_screen_no_history(music_screen)) \
	X(tracks, text_list("music_all_tracks", LIBRARY_LIST_TRACKS)) \
	X(tracks_menu, text_press(&icon_ellipsis_vertical)) \
	X(albums, text_list("albums", LIBRARY_LIST_ALBUMS)) \
	X(artists, text_list("artists", LIBRARY_LIST_ARTISTS)) \
	X(album_artists, text_list("music_album_artists", LIBRARY_LIST_ALBUM_ARTISTS)) \
	X(genres, text_list("music_genres", LIBRARY_LIST_GENRES)) \
	X(years, text_list("music_year", LIBRARY_LIST_YEARS)) \
	X(favourites, text_list("favourites", LIBRARY_LIST_FAVOURITES)) \
	X(most_played, text_list("music_most_played", LIBRARY_LIST_MOST_PLAYED)) \
	X(recently_played, text_list("music_recently_added", LIBRARY_LIST_RECENTLY_PLAYED)) \
	X(artist, medialist_open_artist("Pink Floyd")) \
	X(artist_menu, text_press(&icon_ellipsis_vertical)) \
	X(album, medialist_open("The Dark Side of the Moon", LIBRARY_LIST_TRACKS, LIBRARY_FILTER_ALBUM, "The Dark Side of the Moon")) \
	X(album_menu, text_press(&icon_ellipsis_vertical)) \
	X(folders, browser_open_dir_public(getenv("SONIX_SD_ROOT"))) \
	X(folders_menu, text_press(&icon_ellipsis_vertical)) \
	X(files, filespage_open()) \
	X(files_menu, text_press(&icon_ellipsis_vertical)) \
	X(playlists, playlistpage_open()) \
	X(playlists_menu, text_press(&icon_ellipsis_vertical)) \
	X(history, historypage_open(NULL)) \
	X(history_menu, text_press(&icon_ellipsis_vertical)) \
	X(details, trackmenu_details_open(getenv("SONIX_UI_TEST_NEXT"))) \
	X(queue, trackmenu_open_queue()) \
	X(queue_menu, text_press(&icon_ellipsis_vertical)) \
	X(player, player_sheet_open(false)) \
	X(player_menu, (player_sheet_open(false), trackmenu_open(NULL))) \
	X(player_orders, (player_sheet_open(false), player_playback_mode_menu())) \
	X(player_sleep, (player_sheet_open(false), player_sleep_sheet_open())) \
	X(player_chain, (player_sheet_open(false), player_chain_open())) \
	X(lyrics_search, text_lyrics()) \
	X(search, search_open()) \
	X(search_found, search_open_query("e")) \
	X(audiobooks, switch_screen_no_history(audiobooks_screen)) \
	X(audiobooks_menu, text_press(&icon_ellipsis_vertical)) \
	X(audiobook_settings, switch_screen_no_history(audiobooksettings_screen)) \
	X(audiobook_controls, switch_screen_no_history(audiobookcontrols_screen)) \
	X(audiobook_bookmarks, audiobookextras_open_bookmarks()) \
	X(library_scan, switch_screen_no_history(libraryscan_screen)) \
	X(library_folders, libraryscan_open_folders()) \
	X(music_tiles, switch_screen_no_history(musictiles_screen)) \
	X(ebooks, ebookpage_open()) \
	X(ebooks_menu, text_press(&icon_ellipsis_vertical)) \
	X(ebook_settings, switch_screen_no_history(ebooksettings_screen)) \
	X(ebook_bookmarks, ebookmarkspage_open()) \
	X(streaming, switch_screen_no_history(streaming_screen)) \
	X(radio, switch_screen_no_history(radiopage_screen)) \
	X(radio_menu, text_press(&icon_ellipsis_vertical)) \
	X(radio_search, switch_screen_no_history(radiosearch_screen)) \
	X(podcasts, switch_screen_no_history(podcast_screen)) \
	X(podcasts_menu, text_press(&icon_ellipsis_vertical)) \
	X(podcasts_followed, podcastpage_open_followed()) \
	X(podcast_settings, switch_screen_no_history(podcastpage_settings_screen())) \
	X(podcast_import, podcastopml_open_import()) \
	X(podcasts_card, switch_screen_no_history(podcastcard_screen)) \
	X(qobuz, switch_screen_no_history(qobuz_screen)) \
	X(tidal, switch_screen_no_history(tidal_screen)) \
	X(yandex, switch_screen_no_history(yandex_screen)) \
	X(zvuk, switch_screen_no_history(zvuk_screen)) \
	X(subsonic, switch_screen_no_history(subsonic_screen)) \
	X(spotify, spotifypage_open()) \
	X(networks, switch_screen_no_history(wireless_screen)) \
	X(wifi, switch_screen_no_history(wifisettings_screen)) \
	X(bluetooth, switch_screen_no_history(btsettings_screen)) \
	X(transfer, switch_screen_no_history(wifitransfer_screen)) \
	X(bt_receiver, switch_screen_no_history(btreceiverpage_screen)) \
	X(usb_dac, switch_screen_no_history(dacpage_screen)) \
	X(metronome, switch_screen_no_history(metronomepage_screen)) \
	X(gearboy, switch_screen_no_history(gearboypage_screen)) \
	X(gearboy_settings, switch_screen_no_history(gearboysettings_screen)) \
	X(peq_presets, switch_screen_no_history(peqsettings_screen())) \
	X(peq, switch_screen_no_history(peqpage_screen())) \
	X(autoeq, peqautoeq_open()) \
	X(recovery, recoverywizard_open(NULL)) \
	X(home, switch_screen_no_history(main_menu_screen)) \
	X(home_menu, main_menu_ask_reset()) \
	X(book_resume, bookresume_menu()) \
	X(question, confirm_show(tr("delete_the_playlist"), tr("power_screen_never_note"), tr("delete"), text_nothing, NULL)) \
	X(control_centre, quickpanel_open()) \
	X(volume, volume_overlay_show(40)) \
	X(clock, timeset_show()) \
	X(welcome, welcome_show_first_boot()) \
	X(power_menu, powermenu_show()) // stays up: the last

#define TEXT_OPENER(name, ...) \
	static void text_open_##name(void) { __VA_ARGS__; }
TEXT_PAGES(TEXT_OPENER)
#define TEXT_ENTRY(name, ...) {#name, text_open_##name},
static const struct {
	const char *name;
	void (*open)(void);
} text_pages[] = {TEXT_PAGES(TEXT_ENTRY)};

// Something in every list, and a track loaded; false while the library is read.
static bool text_prepare(void) {
	if (library_scan_running())
		return false;
	char root[512];
	snprintf(root, sizeof(root), "%s/Audiobooks", getenv("SONIX_SD_ROOT"));
	assert(audiobookdb_scan_start(root));
	assert(library_history_record_at(library_database_epoch(), getenv("SONIX_UI_TEST_TRACK"), "Time", "Pink Floyd", 1) > 0);
	const char *paths[2] = {getenv("SONIX_UI_TEST_NEXT"), getenv("SONIX_UI_TEST_TRACK")};
	playlist_set_mode(PLAYBACK_MODE_NORMAL);
	device_state_play_list(paths, 2, 0);
	player_refresh_now_playing();
	return true;
}

static void text_states(lv_timer_t *timer) {
	static int step, page = -1, waiting;
	const int count = (int)(sizeof(text_pages) / sizeof(text_pages[0]));
	switch (step) {
	case 0:
		hc_setup(timer);
		step++;
		return;
	case 1:
		if (text_prepare())
			step++;
		return;
	case 2:
		if (audiobookdb_scan_running() && waiting++ < 40)
			return;
		if (page >= 0) {
			char name[64];
			lv_obj_t *front = player_sheet_is_open() ? player_screen : lv_screen_active();
			settings_where = text_pages[page].name;
			settings_audit(front);
			settings_audit_over();
			snprintf(name, sizeof(name), "text-%02d-%s", page, text_pages[page].name);
			if (strcmp(getenv("SONIX_UI_TEST_TEXT"), "all") == 0)
				settings_pictures(front, name);
			sx_sheet_close();
			sx_toast_dismiss();
			quickpanel_close();
			confirm_close();
			if (player_sheet_is_open())
				player_sheet_close(false);
		}
		if (++page < count) {
			printf("text: %s\n", text_pages[page].name);
			fflush(stdout);
			text_pages[page].open();
			lv_timer_set_period(timer, 650);
			return;
		}
		printf("UI_TEST_%s text: %d pages at size %d, %d faults\n", settings_faults ? "FAIL" : "PASS", count, fonts_text_size(), settings_faults);
		fflush(stdout);
		assert(!settings_faults);
		exit(0);
	}
}
