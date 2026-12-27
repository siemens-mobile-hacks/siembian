# Sourced by the build and run scripts: the board to build for or run on (BOARD, a pmb887x-emu board name), the
# base port variant of its vendor platform. The models of one platform, their flash and their RAM are told apart at
# run time, so they share one image.
BOARD="${BOARD:-siemens-el71}"
case "$BOARD" in
	siemens-el71|siemens-e71) VARIANT=sg2; ROM_SIZE=0x2F80000 ;;
	*) echo "unknown BOARD: $BOARD" >&2; exit 1 ;;
esac
VARIANT_DIR=baseport/siemens
IMAGE="build/simba-$VARIANT.bin"
