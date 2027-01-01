// Signing in to Spotify from the phone: SONIX_UI_TEST_SPOTIFY_SIGNIN=1, with
// tools/spotify_mock.py for an engine and nobody's account.
//
//   - signed out, the page offers the phone and the file;
//   - the player waits under its own name; leaving the page calls it off, and what the
//     phone does after that signs nobody in;
//   - another service's track does not interrupt the wait;
//   - an account without Premium, no network, an engine that ends: each is said, and the
//     button begins again;
//   - signed in, the page is the library; signed out again, the account is gone.
#include "src/system/device/sysinfo.h"
#include "src/system/streaming/streamcover.h"
#include "src/system/streaming/streamturn.h"

static void ss_phone(const char *does) {
	FILE *file = fopen(getenv("SPOTIFY_MOCK_SIGNIN"), "w");
	assert(file && fprintf(file, "%s\n", does) > 0 && !fclose(file));
}

static void spotify_signin_states(lv_timer_t *timer) {
	static int step, waiting;
	static lv_obj_t *page, *form;
	switch (step) {
	case 0:
		hc_setup(timer);
		break;
	case 1:
		if (++waiting < 5 || library_scan_running())
			return;
		waiting = 0;
		assert(!spotify_logged_in());
		spotifypage_open();
		page = lv_screen_active();
		break;
	case 2:
		assert(pg_shown(tr("spotify_signin_phone")) && pg_shown(tr("spotify_signin_file")) && pg_shown(tr("spotify_check_import")));
		assert(!pg_shown(tr("spotify_liked")) && !pg_shown(tr("leave")) && !pg_shown(tr("spotify_read_only")));
		capture("spotify-signed-out");
		pg_click(tr("spotify_signin_phone"));
		form = lv_screen_active();
		assert(form != page && pg_shown(tr("spotify_signin_starting")));
		break;
	case 3:
		PG_WAIT(pg_shown(tr("spotify_signin_waiting")));
		{
			char steps[1024];
			lv_snprintf(steps, sizeof(steps), tr("spotify_signin_steps"), sysinfo_device_name());
			assert(sysinfo_device_name()[0] && pg_shown(steps) && !pg_shown(tr("stream_retry")));
		}
		capture("spotify-signin-waiting");
		streamturn_abandon_all();
		break;
	case 4:
		if (++waiting < 4)
			return;
		waiting = 0;
		assert(lv_screen_active() == form && pg_shown(tr("spotify_signin_waiting")));
		switch_screen_return_to(page);
		break;
	case 5:
		if (++waiting < 4)
			return;
		waiting = 0;
		ss_phone("ok");
		break;
	case 6:
		if (++waiting < 6)
			return;
		waiting = 0;
		assert(!spotify_logged_in() && lv_screen_active() == page && pg_shown(tr("spotify_signin_phone")));
		ss_phone("check");
		pg_click(tr("spotify_signin_phone"));
		break;
	case 7:
		PG_WAIT(pg_shown(tr("spotify_signin_checking")));
		assert(pg_shown(tr("spotify_signin_phone_says")));
		capture("spotify-signin-checking");
		ss_phone("premium");
		break;
	case 8:
		PG_WAIT(pg_shown(tr("spotify_premium")));
		assert(!spotify_logged_in() && pg_shown(tr("stream_retry")) && !pg_shown(tr("spotify_signin_phone_says")));
		capture("spotify-signin-refused");
		ss_phone("network");
		pg_click(tr("stream_retry"));
		break;
	case 9:
		PG_WAIT(pg_shown(tr("stream_err_no_wifi")));
		ss_phone("timeout");
		pg_click(tr("stream_retry"));
		break;
	case 10:
		PG_WAIT(pg_shown(tr("spotify_signin_timeout")));
		ss_phone("die");
		pg_click(tr("stream_retry"));
		break;
	case 11:
		PG_WAIT(pg_shown(tr("spotify_signin_failed")));
		ss_phone("hold");
		pg_click(tr("stream_retry"));
		break;
	case 12:
		PG_WAIT(pg_shown(tr("spotify_signin_waiting"))); // a new engine after the one that ended
		theme_set_dark(false);
		capture("spotify-signin-light");
		theme_set_dark(true);
		ss_phone("ok");
		break;
	case 13:
		PG_WAIT(lv_screen_active() == page);
		assert(spotify_logged_in() && pg_toast(tr("spotify_signin_done")));
		sx_toast_dismiss();
		assert(pg_shown(tr("spotify_liked")) && pg_shown(tr("spotify_playlists")) && pg_shown(tr("leave")));
		assert(!pg_shown(tr("spotify_signin_phone")) && !pg_shown(tr("spotify_continue")));
		break;
	case 14:
		capture("spotify-signed-in");
		pg_click(tr("spotify_liked"));
		break;
	case 15:
		PG_WAIT(pg_shown("Трек 01"));
		capture("spotify-liked");
		spotify_test_click("Трек 02");
		break;
	case 16: {
		device_state_t state;
		device_state_get(&state);
		PG_WAIT(state.status == AUDIO_STATUS_PLAYING && player_sheet_is_open());
		char jpg[600];
		streamcover_path(state.current_file, jpg, sizeof(jpg));
		PG_WAIT(streamcover_file_valid(jpg)); // the cover comes beside the track
		break;
	}
	case 17:
		if (++waiting < 8)
			return;
		waiting = 0;
		capture("spotify-playing");
		player_sheet_close(false);
		switch_screen_return_to(page);
		break;
	case 18:
		assert(pg_shown(tr("spotify_continue")));
		pg_click(tr("leave"));
		break;
	case 19:
		capture("spotify-sign-out");
		dt_press(tr("leave"));
		break;
	case 20: {
		device_state_t state;
		device_state_get(&state);
		PG_WAIT(!spotify_logged_in() && state.status != AUDIO_STATUS_PLAYING);
		assert(lv_screen_active() == page && pg_shown(tr("spotify_signin_phone")) && !pg_shown(tr("spotify_liked")) && !pg_shown(tr("spotify_continue")));
		break;
	}
	default:
		spotify_stop();
		puts("UI_TEST_PASS Spotify: signing in from the phone, and out");
		fflush(stdout);
		exit(0);
	}
	step++;
}
