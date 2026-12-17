import json
import sys

if sys.argv[1:] not in (["blocked"], ["unrecoverable"], ["pin2"], ["pin2exhausted"]):
    raise SystemExit("Expected blocked, unrecoverable, pin2 or pin2exhausted")
chv = {"pin": "1234", "attempts": 3, "puk": "12345678", "unblock_attempts": 10}
pin = dict(chv, enabled=True, attempts=0, unblock_attempts=1 if sys.argv[1] == "blocked" else 0)
if sys.argv[1] in ("pin2", "pin2exhausted"):
    pin = dict(chv, enabled=False)
    chv = dict(chv, attempts=0, puk="87654321", unblock_attempts=1 if sys.argv[1] == "pin2" else 0)
json.dump({"chv1": pin, "chv2": chv, "files": {}}, sys.stdout)
