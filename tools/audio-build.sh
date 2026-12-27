# Sourced by build-hybrid.sh: create and lock the output directory SIMBA_AUDIO_TEST_DIR and make its path absolute.
testdir=$SIMBA_AUDIO_TEST_DIR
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
