#include <stdint.h>

struct firmware_identity {
	char model[16];
	char vendor[16];
};

[[gnu::used, gnu::section(".firmware_identity")]]
static constexpr firmware_identity SG2_IDENTITY = { "EL71", "SIEMENS" };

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

static constexpr uint32_t EELITE_BASE = 0xA0040000;
static constexpr uint32_t EELITE_SIZE = 0x40000;
static constexpr uint32_t STATE_MASK = 0xAAAAAAAA;
static constexpr uint32_t STATE_VALID = 0xAAAAAA80;
static constexpr uint32_t INLINE_LIMIT = 16;
static constexpr uint32_t BKEY_ID = 320;
static constexpr uint32_t BKEY_SIZE = 16;

extern "C" const uint8_t *get_bkey() {
	auto *base = reinterpret_cast<const uint8_t *>(EELITE_BASE);
	uint32_t cursor = EELITE_SIZE - sizeof(eel_header);
	auto *header = reinterpret_cast<const eel_header *>(base + cursor);
	for (unsigned i = 0; i < sizeof(header->name); ++i) {
		if (header->name[i] != "EELITE\0"[i])
			return nullptr;
	}
	if (header->reserved || header->state != 0xFFFFFFF0)
		return nullptr;
	for (auto word : header->erased) {
		if (word != 0xFFFFFFFF)
			return nullptr;
	}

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
