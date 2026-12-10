# Sourced by the build and run scripts: the board to build for (BOARD, a pmb887x-emu board name) and the base
# port variant and the bootstrap board header it uses.
BOARD="${BOARD:-siemens-el71}"
case "$BOARD" in
	siemens-el71|siemens-el71_32m) VARIANT=sg2 ;;
	*) echo "unknown BOARD: $BOARD" >&2; exit 1 ;;
esac
VARIANT_DIR="baseport/siemens-$VARIANT"
BOARD_CONFIG="$VARIANT_DIR/bootstrap/board/$BOARD.h"
