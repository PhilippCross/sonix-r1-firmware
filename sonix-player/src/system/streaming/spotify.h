#ifndef SONIX_SPOTIFY_H
#define SONIX_SPOTIFY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Signing in from the phone: the player joins the list of devices in the Spotify app and
// is chosen there. The steps arrive on the GUI thread; `error` is the engine's word for
// what went wrong, for spotify_error_key().
typedef enum {
	SPOTIFY_SIGNIN_WAITING,	 // in the list, for up to five minutes
	SPOTIFY_SIGNIN_CHECKING, // chosen: connecting to the account
	SPOTIFY_SIGNIN_DONE,	 // saved
	SPOTIFY_SIGNIN_FAILED
} spotify_signin_t;
typedef void (*spotify_signin_cb)(spotify_signin_t step, const char *error);

typedef struct {
	char kind[16], id[23], title[256], artist[256], album[256], album_id[23];
	uint32_t duration_ms;
} spotify_item_t;

// Init registers hooks only. Network/IPC functions are worker-thread only.
void spotify_init(void);
bool spotify_logged_in(void);
char *spotify_request(const char *op, const char *id, const char *query, int offset);
unsigned spotify_browse_begin(void);
char *spotify_browse(const char *op, const char *id, const char *query, int offset, const char *cursor, unsigned ticket);
bool spotify_parse_item(const char *json, spotify_item_t *item);
void spotify_remember(const spotify_item_t *item);
bool spotify_track_path(const char *id, char *out, size_t size);
// GUI thread. `name` is what the phone shows. Beginning again starts over; after a cancel
// no step arrives.
bool spotify_signin_begin(const char *name, spotify_signin_cb cb);
void spotify_signin_cancel(void);
// GUI thread: stops what plays from Spotify and forgets the account.
void spotify_sign_out(void);
void spotify_stop(void);
void spotify_resume(void);
void spotify_sleep(void);
const char *spotify_error_key(const char *code);
#endif
