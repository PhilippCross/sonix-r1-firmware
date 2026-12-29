#ifndef OTA_H
#define OTA_H

#include <stdbool.h>

// Firmware update over the network: the newest eligible release on the
// project's GitHub page that carries this model's .upt, downloaded to the card
// under the name firmware.h looks for. Installing it is then the same step as
// an update from the card.
//
// The repository is "ota-repo" in system-info.json, "owner/name". There is no
// other to fall back on: a firmware that names none has no update over the
// network (ota_available()), rather than somebody else's.
//
// A release needs an uploaded "<update_stem>.upt" asset for this model. Its
// version comes from a whole "Sonix-Version: 1.3.0-ui3-alpha26" body line (also
// accepted inside a one-line HTML comment), or a numeric tag when no marker
// exists. Duplicate or malformed markers fail closed. Titles and dates never
// decide version order. The UI generation and alpha/beta/rc counters count;
// the highest version above OS_version wins. Prereleases -- marked so on GitHub
// or alpha/beta/rc by their version -- are test builds, and count only for a
// check that asks for them. Drafts never count, and neither does an asset
// GitHub gives no SHA-256 for: the recovery kernel writes what it is handed.
// When no newer usable release was found, an unversioned compatible release
// is a check error, not "up to date". Body metadata is read in full within the
// response budget; OTA_NOTES_MAX limits only the displayed notes preview.
//
// Both steps run on a worker thread, one at a time. The interface polls
// ota_state() and the rest; nothing here calls back into it.

typedef enum {
	OTA_IDLE = 0,
	OTA_CHECKING,
	OTA_DOWNLOADING,
	OTA_FINISHED, // ota_result() says how
} ota_state_t;

typedef enum {
	OTA_OK = 0,			 // check: a newer release is in ota_release(); download: the file is in place
	OTA_UP_TO_DATE,		 // check: nothing newer for this model
	OTA_NO_NETWORK,		 // Wi-Fi is not connected
	OTA_NO_MODEL,		 // system-info.json names no model this build knows
	OTA_CHECK_FAILED,	 // the release list could not be fetched or read
	OTA_NO_CARD,		 // no microSD mounted
	OTA_NO_SPACE,		 // not enough room on the card for the file
	OTA_DOWNLOAD_FAILED, // the connection failed or ended early, or the card refused a write
	OTA_CORRUPT,		 // the file arrived whole but its size or SHA-256 does not match the release
	OTA_CANCELLED,
} ota_result_t;

#define OTA_NOTES_MAX 6000

typedef struct {
	char tag[32];
	char version[64];		  // what the marker or the tag says, without a leading "v"
	char name[128];			  // the release title, the tag when it has none
	char notes[OTA_NOTES_MAX]; // the release description, Markdown as written, cut at OTA_NOTES_MAX
	long size;				  // bytes
	char url[512];			  // browser_download_url of the asset
	char sha256[65];		  // from the asset's "digest"
} ota_release_t;

// Whether this firmware says where its releases are.
bool ota_available(void);

// Starts looking for a release, among the test builds too when asked to. False
// when a check or a download is already running.
bool ota_check_start(bool test_builds);

// Downloads the release found by the last successful check. False when there
// is none, or something is already running.
bool ota_download_start(void);

// Asks the running step to stop. It ends in OTA_FINISHED with OTA_CANCELLED,
// unless it had already finished.
void ota_cancel(void);

// The card is about to go -- to a computer, or out of its slot: a download
// lets go of its file. Never waits. A check is left alone.
void ota_card_release(void);

ota_state_t ota_state(void);
ota_result_t ota_result(void);

// The release the last check found. Only meaningful after a check that
// finished with OTA_OK, and unchanged until the next check starts.
const ota_release_t *ota_release(void);

// Bytes written so far and bytes expected, for the progress bar.
void ota_progress(long *done, long *total);

// Back to OTA_IDLE once the interface has read a finished result.
void ota_acknowledge(void);

// True while a check or a download is in progress: power.c keeps the device
// and the Wi-Fi radio awake for it.
bool ota_busy(void);

// The version installed, as system-info.json gives it; "" when unknown.
const char *ota_installed_version(void);

#endif /* OTA_H */
