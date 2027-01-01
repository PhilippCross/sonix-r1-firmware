#ifndef SAVEPROGRESS_H
#define SAVEPROGRESS_H

// How far saving to the card has got, over all that was asked of the services: a file
// that is there, or that would not come, counts whole, the one coming now by its part.
// For the ring in the status bar.

#define SAVEPROGRESS_NONE -1 // nothing is being saved, or it was called off
#define SAVEPROGRESS_DONE 100 // all of it has ended, and something was saved

// 0 to 99 while there is something to do. Once it has ended it says DONE till the next
// time something is asked for: the ring stands closed for a moment, by its own clock.
int saveprogress_percent(void);

#endif /* SAVEPROGRESS_H */
