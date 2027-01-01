#ifndef VIDEO_FILM_H
#define VIDEO_FILM_H

#include <libavutil/frame.h>
#include <stdbool.h>
#include <stdint.h>

// A film being played: read, decoded and timed on threads of its own, so that whoever
// draws only asks which picture is due.
//
//   reader    takes the file apart into packets, some seconds ahead;
//   sound     decodes into the toolkit's ring, as much as fits: over half a second. It
//             has nothing to wait for but that ring, so a heavy picture does not starve it;
//   picture   decodes up to a second ahead, by the memory there is.
//
// Time is what is heard (sonix_sound_heard), and the picture goes by it. There is no
// second clock to drift away from it; only where there is no sound does the time of day
// do. When the pictures kept ready run out, it is the picture that gives something up, a
// little at a time: the smoothing between blocks where nobody sees it, then the pictures
// no other is made from, and at worst it jumps to the next one that stands by itself.
//
// All times are microseconds from the beginning of the film.

typedef enum {
	FILM_FINE,
	FILM_GONE,	  // no such file, or it cannot be read
	FILM_STRANGE, // nothing here can take it apart
	FILM_CODEC,	  // nor decode its picture
	FILM_LARGE,
} film_trouble_t;

#define FILM_TRACKS 6
#define FILM_MOST_POINTS (1280 * 720)

typedef struct {
	int64_t length; // 0: it does not say
	int width, height;
	int shown_width; // with the shape of its points taken in
	int rate;		 // of the sound as it is to be played, 0: there is none
	int sounds, texts;
	char sound[FILM_TRACKS][24], text[FILM_TRACKS][24]; // what they are called: "rus"
	char codec[16];
	char title[160]; // what somebody wrote into it, or ""
} film_info_t;

film_trouble_t film_open(const char *path, film_info_t *info);
void film_rate(int rate);	   // of the sound, when it was opened for another film already
bool film_fits(void);		   // the larger ones may take more memory than there is
void film_start(int64_t from); // after sonix_open(); it does not run yet
void film_close(void);

void film_run(bool on);
bool film_runs(void);

// To the place nearest to `to` where a picture stands by itself; `way` 1 or -1: past
// where it is now, whatever is nearest.
void film_go(int64_t to, int way);

int64_t film_at(void);
bool film_waits(void); // for the disk or the decoders, after film_go()
bool film_over(void);  // to its end

// The picture to be shown now, or NULL: the last one still is. It is the caller's until
// the next one is given. `wait`: how long until there may be another.
const AVFrame *film_picture(int64_t *wait);

int film_sound(void);
void film_set_sound(int track);
int film_text(void);			  // -1: none
void film_set_text(int track);
const char *film_says(int64_t at); // what that track has to say; "" for nothing

// One picture from about there, for the list: no threads, no sound. film_open() before
// it, film_close() after. NULL when there is none.
const AVFrame *film_glimpse(int64_t from);

typedef struct {
	int decoded, left_out; // pictures; those not even decoded
	int late;			   // decoded, but not shown for being late
	int level;			   // what is given up now, 0 to 5
	int worst;			   // the most it was
	int kept;			   // this many are decoded ahead at most
	int jumps;
} film_work_t;
film_work_t film_work(void);

#endif
