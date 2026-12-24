# Sourced by the audio runners after selecting the board.
if [ "$(cat build/bootstrap/board 2>/dev/null)" != "$IMAGE_NAME" ]; then
	echo "Run tools/build-bootstrap.sh for $IMAGE_NAME first" >&2
	exit 1
fi
testdir=${SIMBA_AUDIO_TEST_DIR:-build/audio}
case "$testdir" in
	/*) ;;
	*) testdir="$PWD/$testdir" ;;
esac
case "$testdir" in
	*[!a-zA-Z0-9_./+-]*) echo "Unsupported audio output path: $testdir" >&2; exit 1 ;;
esac
mkdir -p -m 700 "$testdir"
if [ -L "$testdir" ] || [ ! -O "$testdir" ] || [ "$((0$(stat -c '%a' "$testdir") & 022))" -ne 0 ]; then
	echo "Expected an owned directory without group or other write access at $testdir" >&2
	exit 1
fi
if [ ! /proc/self/fd/9 -ef "$testdir" ]; then
	exec 9< "$testdir"
fi
flock -n 9 || { echo "Audio build in use at $testdir" >&2; exit 1; }
export SIMBA_AUDIO_TEST_DIR="$testdir"
export PYTHONDONTWRITEBYTECODE=1

use_stereo_output() {
	board=${SIMBA_BOARD_CONFIG:-$HOME/dev/sie/pmb887x-emu/hwdb/board/$BOARD.toml}
	cat > "$testdir/stereo.toml" <<EOF
[board]
extends = "$(realpath --relative-to="$testdir" "$board")"
[peripheral.LOUDSPEAKER]
pins = { A = "PMIC:STEREO1_OUT", B = "PMIC:STEREO2_OUT" }
EOF
	export SIMBA_BOARD_CONFIG="$testdir/stereo.toml"
}
