#include <stdint.h>

struct eel_header {
	char name[8];
	uint16_t sequence;
	uint16_t reserved;
	uint32_t state;
	uint32_t erased[4];
};

struct eel_entry {
	uint32_t state;
	uint32_t id;
	uint32_t size;
	uint32_t offset;
	uint32_t reserved[4];
};

static_assert(sizeof(eel_header) == 32);
static_assert(sizeof(eel_entry) == 32);

static constexpr uint32_t FLASH_BASE = 0xA0000000;
static constexpr uint32_t ROM_BASE = 0xA0080000;
static constexpr uint32_t SCAN_STEP = 0x10000;
static constexpr uint32_t EELITE_SIZE = 0x40000;
static constexpr uint32_t STATE_MASK = 0xAAAAAAAA;
static constexpr uint32_t STATE_VALID = 0xAAAAAA80;
static constexpr uint32_t INLINE_LIMIT = 16;
static constexpr uint32_t BKEY_ID = 320;
static constexpr uint32_t BKEY_SIZE = 16;

static bool is_eelite(const eel_header *header) {
	for (unsigned i = 0; i < sizeof(header->name); ++i) {
		if (header->name[i] != "EELITE\0"[i])
			return false;
	}
	if (header->reserved || header->state != 0xFFFFFFF0)
		return false;
	for (auto word : header->erased) {
		if (word != 0xFFFFFFFF)
			return false;
	}
	return true;
}

// EELITE lies between the bootcore and the ROM and ends with its header
static const uint8_t *find_eelite() {
	for (uint32_t end = FLASH_BASE + EELITE_SIZE; end <= ROM_BASE; end += SCAN_STEP) {
		if (is_eelite(reinterpret_cast<const eel_header *>(end) - 1))
			return reinterpret_cast<const uint8_t *>(end - EELITE_SIZE);
	}
	return nullptr;
}

extern "C" const uint8_t *get_bkey() {
	auto *base = find_eelite();
	if (!base)
		return nullptr;

	uint32_t cursor = EELITE_SIZE - sizeof(eel_header);
	while (cursor >= sizeof(eel_entry)) {
		cursor -= sizeof(eel_entry);
		auto *entry = reinterpret_cast<const eel_entry *>(base + cursor);
		uint32_t state = entry->state & STATE_MASK;
		if (state == STATE_MASK)
			break;

		uint32_t size = entry->size;
		if (size <= INLINE_LIMIT) {
			if (cursor < sizeof(eel_entry))
				return nullptr;
			cursor -= sizeof(eel_entry);
		}
		if (state != STATE_VALID || (entry->id & 0xFFFFFF) != BKEY_ID)
			continue;

		if (size < BKEY_SIZE)
			return nullptr;
		uint32_t offset = cursor;
		if (size > INLINE_LIMIT) {
			offset = entry->offset;
			if (offset > cursor || size > cursor - offset)
				return nullptr;
		}

		auto *result = reinterpret_cast<uint8_t *>(0x80030);
		for (unsigned i = 0; i < BKEY_SIZE; ++i)
			result[i] = base[offset + i];
		return result;
	}
	return nullptr;
}
