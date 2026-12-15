#include <stdbool.h>
#include <string.h>
#include "replace.h"

#define REPLACE_MAGIC 0x32504C52u

struct replace_intent {
	uint32_t magic;
	uint32_t crc;
	uint32_t original;
	uint32_t replacement;
	char target[SIEFFS_PATH_MAX];
};

_Static_assert(offsetof(struct replace_intent, target) == 16, "FFS_C replacement log layout");

static uint32_t intent_crc(const struct replace_intent *intent, size_t size) {
	const uint8_t *bytes = (const uint8_t *) intent;
	uint32_t crc = 0xffffffffu;
	for (size_t i = offsetof(struct replace_intent, original); i < size; i++) {
		crc ^= bytes[i];
		for (int bit = 0; bit < 8; bit++)
			crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
	}
	return ~crc;
}

static int file_id(sieffs_volume_t *volume, const char *path, uint32_t *id) {
	sieffs_file_t file;
	int r = sieffs_open(volume, path, SIEFFS_O_RDONLY, NULL, &file);
	if (r)
		return r;
	*id = file.id;
	return sieffs_close(&file);
}

static int finish_replace(sieffs_volume_t *volume, const struct replace_intent *intent) {
	uint32_t backup;
	int r = file_id(volume, REPLACE_BACKUP, &backup);
	if (r && r != SIEFFS_ERR_NOENT)
		return r;
	bool saved = r == SIEFFS_OK;
	if (saved && backup != intent->original)
		return SIEFFS_ERR_IO;

	uint32_t target;
	r = file_id(volume, intent->target, &target);
	if (r == SIEFFS_ERR_NOENT && !saved)
		return SIEFFS_ERR_IO;
	if (r == SIEFFS_ERR_NOENT) {
		r = sieffs_rename(volume, REPLACE_BACKUP, intent->target);
	} else if (!r && target == intent->replacement) {
		if (saved)
			r = sieffs_unlink(volume, REPLACE_BACKUP);
	} else if (!r && (saved || target != intent->original)) {
		return SIEFFS_ERR_IO;
	}
	if (r)
		return r;
	return sieffs_unlink(volume, REPLACE_LOG);
}

int f32_recover_replace(sieffs_volume_t *volume) {
	sieffs_file_t file;
	int r = sieffs_open(volume, REPLACE_LOG, SIEFFS_O_RDONLY, NULL, &file);
	if (r == SIEFFS_ERR_NOENT)
		return SIEFFS_OK;
	if (r)
		return r;

	struct replace_intent intent;
	uint32_t expected = file.size;
	uint32_t log_id = file.id;
	int size = sieffs_read(&file, &intent, sizeof(intent));
	r = sieffs_close(&file);
	if (r)
		return r;
	if (size < 0)
		return size;
	if ((uint32_t) size != expected || expected <= offsetof(struct replace_intent, target))
		return SIEFFS_ERR_IO;
	if (intent.magic != REPLACE_MAGIC || intent.crc != intent_crc(&intent, expected))
		return SIEFFS_ERR_IO;
	if (intent.original == intent.replacement ||
		intent.original == log_id || intent.replacement == log_id)
		return SIEFFS_ERR_IO;
	size_t length = expected - offsetof(struct replace_intent, target);
	if (intent.target[0] != '/' || intent.target[length - 1] || strlen(intent.target) + 1 != length)
		return SIEFFS_ERR_IO;
	return finish_replace(volume, &intent);
}

int f32_replace_existing(sieffs_volume_t *volume, const char *source, const char *target, uint8_t *piece) {
	struct replace_intent intent;
	int r = file_id(volume, target, &intent.original);
	if (r)
		return r;
	r = file_id(volume, source, &intent.replacement);
	if (r)
		return r;
	size_t length = strlen(target) + 1;
	if (length > sizeof(intent.target))
		return SIEFFS_ERR_NAMETOOLONG;
	uint32_t size = offsetof(struct replace_intent, target) + length;
	uint32_t free_bytes;
	sieffs_statvfs(volume, NULL, &free_bytes);
	if (free_bytes < size)
		return SIEFFS_ERR_NOSPC;
	uint32_t backup;
	r = file_id(volume, REPLACE_BACKUP, &backup);
	if (!r)
		return SIEFFS_ERR_EXIST;
	if (r != SIEFFS_ERR_NOENT)
		return r;

	intent.magic = REPLACE_MAGIC;
	memcpy(intent.target, target, length);
	intent.crc = intent_crc(&intent, size);
	sieffs_file_t file;
	r = sieffs_open(volume, REPLACE_LOG, SIEFFS_O_WRONLY | SIEFFS_O_CREAT | SIEFFS_O_EXCL, piece, &file);
	if (r)
		return r;
	int written = sieffs_write(&file, &intent, size);
	r = sieffs_close(&file);
	if (written != (int) size || r) {
		int cleanup = sieffs_unlink(volume, REPLACE_LOG);
		if (cleanup && cleanup != SIEFFS_ERR_NOENT) {
			volume->readonly = 1;
			return cleanup;
		}
		if (r)
			return r;
		return written < 0 ? written : SIEFFS_ERR_IO;
	}

	r = sieffs_rename(volume, target, REPLACE_BACKUP);
	if (!r)
		r = sieffs_rename(volume, source, target);
	int cleanup = finish_replace(volume, &intent);
	if (cleanup) {
		volume->readonly = 1;
		return cleanup;
	}
	return r;
}
