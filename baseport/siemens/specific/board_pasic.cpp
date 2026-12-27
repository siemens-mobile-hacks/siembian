#include <pasic.h>
#include <siemens_board.h>

const TPasicConfig& PasicBoardConfig() {
	return *static_cast<SiemensBoard*>(Arch::TheAsic())->iModel->iPasic;
}
