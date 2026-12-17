import json
import sys

chv = {"enabled": False, "pin": "1234", "attempts": 3, "puk": "12345678", "unblock_attempts": 10}
files = {
    "3F00/7F40/6F9F": {"data": "a5"},
    "3F00/7F20/6F11": {"data": "5aa5"},
    "3F00/7F20/6F13": {"data": "a5"},
    "3F00/7F20/6F14": {"data": "00411b141b6501" + "ff" * 25},
    "3F00/7F20/6F15": {"data": "01880240"},
    "3F00/7F20/6F48": {"data": "10011002" + "ff" * 250},
    "3F00/7F20/6F46": {"data": b"\x01ABCDEFGHIJKLMNOP".hex()},
}
if sys.argv[1:] == ["--before-update"]:
    files["3F00/7F40/6F9F"]["data"] = "a4"
    files["3F00/7F20/6F11"]["data"] = "a55a"
    files["3F00/7F20/6F13"]["data"] = "5a"
elif sys.argv[1:] == ["--invalid-names"]:
    files = {
        "3F00/7F20/6F48": {"data": "100110"},
        "3F00/7F20/6F14": {"data": "41ff42"},
        "3F00/7F20/6F46": {"data": "0153696d6261" + "ff" * 11, "invalidated": True},
    }
elif sys.argv[1:] == ["--auxiliary"]:
    files["3F00/7F40/6F9F"]["data"] = "a4"
elif sys.argv[1:] == ["--rm170"]:
    files["3F00/7F20/6F48"]["data"] = "10011002"
elif len(sys.argv) == 3 and sys.argv[1] == "--verify":
    with open(sys.argv[2]) as storage:
        saved = json.load(storage)["files"]
    for path, entry in files.items():
        if saved[path]["data"].lower() != entry["data"]:
            raise SystemExit(f"Unexpected data in {path}")
    print("Verified persisted voicemail, forwarding, CSP, ONS, SPN, CBMID and dynamic flags")
    sys.exit(0)
elif len(sys.argv) != 1:
    raise SystemExit("Expected --before-update, --rm170, --invalid-names, --auxiliary or --verify FILE")
json.dump({"chv1": chv, "chv2": chv, "files": files}, sys.stdout)
