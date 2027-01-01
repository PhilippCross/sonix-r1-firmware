#ifndef SONIX_SIGNEDTEXT_H
#define SONIX_SIGNEDTEXT_H

#include <stddef.h>

// A text only the project can have written: the list of plugins, and what each
// of them is made of.
//
//     sonix-signed-1 <what> <Ed25519 signature, base64>\n
//     <the text>
//
// Signed is "sonix-<what>\n" and the text, so a text of one kind is not taken for
// another. The key that signs is not in the sources and never on the player; the
// one that checks is in plugin_key.h.

// The text inside `data`, NULL when the signature is not there or not ours. `data`
// ends with a zero byte that `length` does not count.
const char *signedtext_open(const char *what, const char *data, size_t length);

#endif
