#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "nor_sim.h"
#include "replace.h"

#define BLOCK_COUNT 8
#define CHUNK_SIZE 2048

static sieffs_volume_t volume;
static uint32_t keys[4096], values[4096];
static sieffs_block_t blocks[BLOCK_COUNT];
static uint8_t scratch[8192], piece[CHUNK_SIZE];
static sieffs_config_t config = {
	.layout = SIEFFS_LAYOUT_ELKA,
	.name = "FFS_C",
	.chunk_size = CHUNK_SIZE,
	.index = { keys, values, 4096 },
	.blocks = blocks,
	.scratch = scratch,
	.scratch_size = sizeof(scratch)
};

static const char source[] = "/next";
static const char unrelated[] = "/~replace-00000001.tmp";
#define EXTRA_BYTES 17
static char contents[CHUNK_SIZE + EXTRA_BYTES];

static void write_file(const char *path, char value) {
	sieffs_file_t file;
	int size = config.chunk_size + EXTRA_BYTES;
	assert(!sieffs_open(&volume, path, SIEFFS_O_RDWR | SIEFFS_O_CREAT, piece, &file));
	memset(contents, value, size);
	assert(sieffs_write(&file, contents, size) == size);
	assert(!sieffs_close(&file));
}

static int read_file(const char *path) {
	sieffs_file_t file;
	int size = config.chunk_size + EXTRA_BYTES;
	int r = sieffs_open(&volume, path, SIEFFS_O_RDONLY, NULL, &file);
	if (r == SIEFFS_ERR_NOENT)
		return 0;
	assert(!r);
	assert(file.size == (uint32_t) size);
	assert(sieffs_read(&file, contents, size) == size);
	assert(!sieffs_close(&file));
	for (int i = 1; i < size; i++)
		assert(contents[i] == contents[0]);
	return contents[0];
}

static int remount(nor_sim_t *sim) {
	memset(&volume, 0, sizeof(volume));
	int r = sieffs_mount(&volume, &sim->flash, &config);
	if (r)
		return r;
	return f32_recover_replace(&volume);
}

static void prepare(nor_sim_t *sim, const char *target) {
	sim_init(sim, 0x40000, BLOCK_COUNT, SIM_REGION_RULES | SIM_STRICT);
	memset(&volume, 0, sizeof(volume));
	assert(!sieffs_mount(&volume, &sim->flash, &config));
	assert(!sieffs_format(&volume));
	assert(!sieffs_mkdir(&volume, "/dir"));
	write_file(target, 'O');
	write_file(source, 'N');
	write_file(unrelated, 'U');
	assert(sieffs_rename(&volume, source, target) == SIEFFS_ERR_EXIST);
}

static int check_result(const char *target, bool success) {
	assert(!volume.readonly);
	int value = read_file(target);
	assert(value == 'N' || (!success && value == 'O'));
	assert(read_file(source) == (value == 'O' ? 'N' : 0));
	assert(read_file(unrelated) == 'U');
	sieffs_stat_t st;
	assert(sieffs_stat(&volume, REPLACE_LOG, &st) == SIEFFS_ERR_NOENT);
	assert(sieffs_stat(&volume, REPLACE_BACKUP, &st) == SIEFFS_ERR_NOENT);
	return value;
}

static void test_cuts(const char *target) {
	int cases = 0;
	for (int cut = 0; cut < 200; cut++) {
		int result;
		int recovered = 0;
		for (int retry = 0; ; retry++) {
			assert(retry < 200);
			nor_sim_t sim;
			prepare(&sim, target);

			sim_cut(&sim, sim.ops + cut);
			result = f32_replace_existing(&volume, source, target, piece);
			sim_cut(&sim, sim.ops + retry);
			long before = sim.ops;
			int r = remount(&sim);
			bool complete = !r && !volume.readonly && sim.ops - before < retry;
			if (complete)
				assert(check_result(target, !result) == recovered);
			sim_cut(&sim, -1);
			assert(!remount(&sim));
			int value = check_result(target, !result);
			if (!retry) {
				recovered = value;
			} else {
				assert(value == recovered);
			}
			assert(!sim.failed);
			sim_free(&sim);
			cases++;
			if (complete)
				break;
		}
		if (!result) {
			printf("%.20s: %d writes, %d cut pairs passed\n", target, cut, cases);
			return;
		}
	}
	assert(0);
}

static void test_full(void) {
	nor_sim_t sim;
	const char *target = "/current";
	prepare(&sim, target);
	sieffs_file_t file;
	assert(!sieffs_open(&volume, "/fill", SIEFFS_O_CREAT | SIEFFS_O_WRONLY, piece, &file));
	int written;
	do {
		written = sieffs_write(&file, contents, CHUNK_SIZE);
	} while (written == CHUNK_SIZE);
	assert(written == SIEFFS_ERR_NOSPC);
	int closed = sieffs_close(&file);
	assert(!closed || closed == SIEFFS_ERR_NOSPC);
	for (int i = 0; i < 80; i++) {
		char name[24];
		snprintf(name, sizeof(name), "/extra%d", i);
		int r = sieffs_open(&volume, name, SIEFFS_O_CREAT | SIEFFS_O_WRONLY, piece, &file);
		if (r == SIEFFS_ERR_NOSPC)
			break;
		assert(!r);
		r = sieffs_close(&file);
		if (r == SIEFFS_ERR_NOSPC)
			break;
		assert(!r);
	}
	assert(!remount(&sim));
	uint32_t free_bytes;
	sieffs_statvfs(&volume, NULL, &free_bytes);
	int r = f32_replace_existing(&volume, source, target, piece);
	assert(!free_bytes && r == SIEFFS_ERR_NOSPC);
	assert(!remount(&sim));
	assert(check_result(target, false) == 'O');
	sim_free(&sim);
}

static void test_collision(void) {
	nor_sim_t sim;
	const char *target = "/current";
	prepare(&sim, target);
	write_file(REPLACE_BACKUP, 'U');
	assert(f32_replace_existing(&volume, source, target, piece) == SIEFFS_ERR_EXIST);
	assert(!remount(&sim));
	assert(read_file(REPLACE_BACKUP) == 'U');
	assert(read_file(target) == 'O');
	assert(read_file(source) == 'N');
	sim_free(&sim);
}

static void test_invalid_log(void) {
	nor_sim_t sim;
	const char *target = "/current";
	prepare(&sim, target);
	write_file(REPLACE_LOG, 'U');
	assert(f32_replace_existing(&volume, source, target, piece) == SIEFFS_ERR_EXIST);
	assert(remount(&sim) == SIEFFS_ERR_IO);
	assert(read_file(REPLACE_LOG) == 'U');
	assert(read_file(target) == 'O');
	assert(read_file(source) == 'N');
	sim_free(&sim);
}

static void interrupt_replace(nor_sim_t *sim, const char *target, int installed) {
	for (int cut = 0; cut < 200; cut++) {
		prepare(sim, target);
		sim_cut(sim, sim->ops + cut);
		int r = f32_replace_existing(&volume, source, target, piece);
		sim_cut(sim, -1);
		memset(&volume, 0, sizeof(volume));
		assert(!sieffs_mount(&volume, &sim->flash, &config));
		if (read_file(REPLACE_BACKUP) == 'O' && read_file(target) == installed)
			return;
		assert(r);
		sim_free(sim);
	}
	assert(0);
}

static void test_damaged_path(void) {
	nor_sim_t sim;
	interrupt_replace(&sim, "/current", 0);
	sieffs_file_t file;
	assert(!sieffs_open(&volume, REPLACE_LOG, SIEFFS_O_RDWR, piece, &file));
	int size = sieffs_read(&file, contents, sizeof(contents));
	assert(size == (int) file.size);
	int offset = size - sizeof("/current");
	assert(offset > 0 && !memcmp(contents + offset, "/current", sizeof("/current")));
	contents[offset + 1] = 'b';
	assert(!sieffs_seek(&file, 0, SIEFFS_SEEK_SET));
	assert(sieffs_write(&file, contents, size) == size);
	assert(!sieffs_close(&file));
	assert(remount(&sim) == SIEFFS_ERR_IO);
	assert(read_file(REPLACE_BACKUP) == 'O');
	assert(read_file(source) == 'N');
	assert(!read_file("/burrent"));
	sim_free(&sim);
}

static void test_foreign_backup(void) {
	nor_sim_t sim;
	const char *target = "/current";
	interrupt_replace(&sim, target, 'N');
	assert(!sieffs_rename(&volume, REPLACE_BACKUP, "/saved"));
	write_file(REPLACE_BACKUP, 'U');
	assert(remount(&sim) == SIEFFS_ERR_IO);
	assert(read_file(REPLACE_BACKUP) == 'U');
	assert(read_file("/saved") == 'O');
	assert(read_file(target) == 'N');
	sim_free(&sim);
}

int main(void) {
	test_invalid_log();
	test_damaged_path();
	test_foreign_backup();
	test_collision();
	test_full();
	test_cuts("/current");
	test_cuts("/dir/current");

	// On a volume with smaller pieces the intent spans two records.
	config.chunk_size = 256;
	char path[250] = "/dir/";
	memset(path + 5, 'x', sizeof(path) - 6);
	test_cuts(path);
}
