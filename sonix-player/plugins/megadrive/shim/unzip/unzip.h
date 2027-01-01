#pragma once
#include <stdio.h>
struct zipent {
	char *name;
	unsigned int uncompressed_size, compressed_size;
	int compression_method;
};
typedef struct {
	FILE *fp;
} ZIP;
static inline ZIP *openzip(const char *path) { return (void)path, (ZIP *)NULL; }
static inline struct zipent *readzip(ZIP *zip) { return (void)zip, (struct zipent *)NULL; }
static inline int seekcompresszip(ZIP *zip, struct zipent *entry) { return (void)zip, (void)entry, -1; }
static inline void closezip(ZIP *zip) { (void)zip; }
