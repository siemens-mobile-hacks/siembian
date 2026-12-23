"""Wrap a generated MP3 in OMA DRM 1.0 DCF without issuing a license."""
from pathlib import Path
import os
import subprocess
import sys

source = Path(sys.argv[1])
mime = b"audio/mpeg"
uri = b"cid:simba-playback-test@example.invalid"
header = b"Encryption-Method:AES128CBC;padding=RFC2630\r\n"
iv = os.urandom(16)
encrypted = subprocess.check_output([
	"openssl", "enc", "-aes-128-cbc", "-K", os.urandom(16).hex(), "-iv", iv.hex(), "-in", str(source),
])
source.with_suffix(".dcf").write_bytes(
	bytes([1, len(mime), len(uri)]) + mime + uri + bytes([len(header), 0]) + header + iv + encrypted
)
