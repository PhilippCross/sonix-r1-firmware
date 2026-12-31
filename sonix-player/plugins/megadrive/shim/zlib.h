// The core reads games out of .zip files by itself, with zlib. Here console/zip.c does
// that, and this and unzip/unzip.h are so that the core is built as it is.
#pragma once
#include <stddef.h>
typedef struct {
	const unsigned char *next_in;
	unsigned char *next_out;
	unsigned avail_in, avail_out;
	unsigned long total_in, total_out;
	void *zalloc, *zfree, *opaque;
} z_stream;
typedef unsigned char Bytef;
typedef unsigned char Byte;
typedef unsigned int uInt;
typedef unsigned long uLong;
enum { Z_NO_FLUSH = 0, Z_OK = 0, Z_STREAM_END = 1, Z_FINISH = 4, Z_DATA_ERROR = -3 };
#define Z_NULL 0
#define inflateInit2(stream, bits) ((void)(stream), Z_DATA_ERROR)
#define inflate(stream, flush) ((void)(stream), Z_DATA_ERROR)
#define inflateReset(stream) ((void)(stream), Z_DATA_ERROR)
#define inflateEnd(stream) ((void)(stream), Z_OK)
unsigned long crc32(unsigned long crc, const unsigned char *data, unsigned int size);
typedef void *gzFile;
#define Z_DEFAULT_STRATEGY 0
static inline gzFile gzopen(const char *path, const char *mode) { return (void)path, (void)mode, (gzFile)0; }
static inline int gzread(gzFile file, void *to, unsigned size) { return (void)file, (void)to, (void)size, -1; }
static inline int gzwrite(gzFile file, const void *from, unsigned size) { return (void)file, (void)from, (void)size, -1; }
static inline int gzclose(gzFile file) { return (void)file, 0; }
static inline int gzeof(gzFile file) { return (void)file, 1; }
static inline long gzseek(gzFile file, long at, int from) { return (void)file, (void)at, (void)from, -1L; }
static inline long gztell(gzFile file) { return (void)file, -1L; }
static inline int gzgetc(gzFile file) { return (void)file, -1; }
static inline int gzsetparams(gzFile file, int level, int how) { return (void)file, (void)level, (void)how, 0; }
static inline const char *gzerror(gzFile file, int *error) { return (void)file, *error = 0, ""; }
