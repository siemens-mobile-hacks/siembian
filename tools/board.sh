# Sourced by the build and run scripts: the board to build for or run on (BOARD, a pmb887x-emu board name), the
# base port variant of its vendor platform and its memory configuration. The models of one platform are told apart
# at run time, so they share one image per memory configuration.
BOARD="${BOARD:-siemens-el71}"
case "$BOARD" in
	siemens-el71|siemens-e71) VARIANT=sg2; MEMORY=16m ;;
	siemens-el71_32m) VARIANT=sg2; MEMORY=32m ;;
	*) echo "unknown BOARD: $BOARD" >&2; exit 1 ;;
esac
VARIANT_DIR="baseport/siemens-$VARIANT"
IMAGE_NAME="$VARIANT-$MEMORY"
BOARD_CONFIG="$VARIANT_DIR/bootstrap/board/$IMAGE_NAME.h"
IMAGE="build/simba-$IMAGE_NAME.bin"
