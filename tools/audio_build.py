"""Serialize host audio checks and standalone MMP builds with the audio runners."""
from contextlib import contextmanager
import fcntl
import os
import sys


@contextmanager
def audio_build_directory():
	output = os.environ.get("SIMBA_AUDIO_TEST_DIR") or os.path.join(os.path.dirname(__file__), "..", "build", "audio")
	output = os.path.abspath(output)
	os.makedirs(output, mode=0o700, exist_ok=True)
	info = os.lstat(output)
	if os.path.islink(output) or info.st_uid != os.getuid() or info.st_mode & 0o022:
		sys.exit(f"Expected an owned directory without group or other write access at {output}")
	# Audio scripts hold the same directory lock across the entire build and guest run.
	inherited = os.path.exists(9) and os.path.samestat(os.fstat(9), info)
	fd = 9 if inherited else os.open(output, os.O_DIRECTORY)
	try:
		try:
			fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
		except BlockingIOError:
			sys.exit(f"Audio build in use at {output}")
		yield output
	finally:
		if not inherited:
			os.close(fd)
