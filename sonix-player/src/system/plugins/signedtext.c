#include "signedtext.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "plugin_key.h"
#include "src/system/core/base64.h"
#include "src/system/net/crypto.h"

#define MARK "sonix-signed-1 "

#ifdef HOST_BUILD
// On a computer the tests sign with a key of their own.
static bool test_key(uint8_t key[CRYPTO_ED25519_KEY_SIZE]) {
	const char *hex = getenv("SONIX_PLUGIN_KEY");
	if (!hex || strlen(hex) != CRYPTO_ED25519_KEY_SIZE * 2)
		return false;
	for (int i = 0; i < CRYPTO_ED25519_KEY_SIZE; i++) {
		unsigned byte;
		if (sscanf(hex + i * 2, "%2x", &byte) != 1)
			return false;
		key[i] = (uint8_t)byte;
	}
	return true;
}
#endif

static bool signature_ours(const uint8_t *signature, const char *message, size_t length) {
#ifdef HOST_BUILD
	uint8_t key[CRYPTO_ED25519_KEY_SIZE];
	if (test_key(key) && crypto_ed25519_verify(key, signature, message, length))
		return true;
#endif
	for (size_t i = 0; i < sizeof(PLUGIN_KEYS) / sizeof(PLUGIN_KEYS[0]); i++)
		if (crypto_ed25519_verify(PLUGIN_KEYS[i], signature, message, length))
			return true;
	return false;
}

const char *signedtext_open(const char *what, const char *data, size_t length) {
	const char *end = memchr(data, '\n', length < 512 ? length : 512);
	size_t mark = strlen(MARK), kind = strlen(what);
	if (!end || (size_t)(end - data) < mark + kind + 1 || memcmp(data, MARK, mark) || memcmp(data + mark, what, kind) || data[mark + kind] != ' ')
		return NULL;
	const char *code = data + mark + kind + 1;
	size_t got = 0;
	uint8_t *signature = base64_decode(code, (size_t)(end - code), 128, &got);
	const char *text = end + 1;
	size_t text_length = length - (size_t)(text - data);
	size_t head = strlen("sonix-") + kind + 1;
	char *message = signature && got == CRYPTO_ED25519_SIGNATURE_SIZE ? malloc(head + text_length + 1) : NULL;
	bool ours = false;
	if (message) {
		snprintf(message, head + 1, "sonix-%s\n", what);
		memcpy(message + head, text, text_length);
		ours = signature_ours(signature, message, head + text_length);
	}
	free(message);
	free(signature);
	if (!ours)
		printf("plugins: a %s that is not signed by the project\n", what);
	return ours ? text : NULL;
}
