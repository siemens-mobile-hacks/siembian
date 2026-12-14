#include <stdint.h>

extern "C" int run_tests() {
	auto *flash = reinterpret_cast<uint32_t *>(0xA0040000);
	auto *header = flash + 0x3FFE0 / 4;
	auto *entry = header - 8;
	auto *result = reinterpret_cast<uint8_t *>(0x80030);
	using service = const uint8_t *(*)();
	auto read = *reinterpret_cast<service *>(0xA008FE04);

	for (auto *word = flash; word < header + 8; ++word)
		*word = 0xFFFFFFFF;
	header[0] = 0x494C4545;
	header[1] = 0x4554;
	header[2] = 0;
	header[3] = 0xFFFFFFF0;
	if (read())
		return 1;

	entry[0] = 0xFFFFFF00;
	entry[1] = 320;
	entry[2] = 16;
	entry -= 16;
	entry[0] = 0xFFFFFFC0;
	entry[1] = 0x41000140;
	entry[2] = 16;
	auto *data = reinterpret_cast<uint8_t *>(entry - 8);
	for (unsigned i = 0; i < 16; ++i)
		data[i] = i + 1;
	if (read() != result)
		return 2;
	for (unsigned i = 0; i < 16; ++i) {
		if (result[i] != i + 1)
			return 3;
	}

	entry[2] = 15;
	if (read())
		return 4;
	entry[2] = 32;
	entry[3] = 0xFFFFFFF0;
	if (read())
		return 5;
	entry[3] = 0x400;
	auto *external = reinterpret_cast<uint8_t *>(flash) + 0x400;
	for (unsigned i = 0; i < 32; ++i)
		external[i] = 32 - i;
	result[16] = 0x55;
	if (read() != result)
		return 6;
	for (unsigned i = 0; i < 16; ++i) {
		if (result[i] != 32 - i)
			return 7;
	}
	if (result[16] != 0x55)
		return 8;
	header[0] = 0;
	if (read())
		return 9;
	return 0;
}
