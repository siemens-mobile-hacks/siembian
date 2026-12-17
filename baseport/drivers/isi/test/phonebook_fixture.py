import argparse
import json
import sys


def contact(name, number, extension=255):
    alpha = bytes.fromhex(name).ljust(14, b"\xff")
    bcd = bytes.fromhex(number)
    return (alpha + bytes([len(bcd)]) + bcd.ljust(12, b"\xff") + bytes([extension])).hex()


parser = argparse.ArgumentParser()
profile = parser.add_mutually_exclusive_group()
profile.add_argument("--verify-fdn-write", metavar="STORAGE")
profile.add_argument("--fdn-only", action="store_true")
profile.add_argument("--fdn-active", action="store_true")
profile.add_argument("--fdn-shared", action="store_true")
profile.add_argument("--verify-fdn-shared", metavar="STORAGE")
profile.add_argument("--verify-fdn-active", metavar="STORAGE")
profile.add_argument("--verify-fdn-inactive", metavar="STORAGE")
profile.add_argument("--clear", action="store_true")
profile.add_argument("--verify-clear", metavar="STORAGE")
profile.add_argument("--extensions", action="store_true")
profile.add_argument("--verify-extensions", metavar="STORAGE")
profile.add_argument("--write", action="store_true")
profile.add_argument("--verify", metavar="STORAGE")
profile.add_argument("--reset-write", action="store_true")
profile.add_argument("--verify-reset-write", metavar="STORAGE")
profile.add_argument("--verify-lost-extension", metavar="STORAGE")
args = parser.parse_args()
records = ["ff" * 28] * 250
records[1] = contact("416c696365", "91 21 43 f5")
records[2] = contact("82 0f 04 00", "81 11")
records[3] = contact("80 041c 0438 0440", "81 98 76")
long_number = "91 21 43 65 87 09 21 43 65 87 09"
records[4] = contact("4c6f6f70", long_number, 3)
records[5] = contact("426164", long_number, 11)
records[6] = contact("53697a65", long_number, 5)
records[7] = contact("46756c6c", long_number, 7)
records[8] = contact("4d6178", "81 21 43 65 87 09 21 43 65 87 09", 7)
records[247] = contact("53", "81 21", 2)
records[248] = contact("4c6f6e67", long_number, 1)
records[249] = contact("81 03 08 41 90 91", "81 11 22")
chv = {"enabled": False, "pin": "1234", "attempts": 3, "puk": "12345678", "unblock_attempts": 10}
files = {"3F00/7F10/6F3A": {"records": records}}
files["3F00/7F10/6F40"] = {"records": [contact("4d65", long_number, 2)]}
files["3F00/7F10/6F3B"] = {"records": [contact("82 02 04 00 90 91", "81 21"), contact("46", long_number, 1)] + ["ff" * 28] * 8}
ext = [
    "020a1032547698103254769802",
    "020221f3ffffffffffffffff06",
    "020111ffffffffffffffffff04",
    "020122ffffffffffffffffff03",
    "020b00000000000000000000ff",
    "011234567890123456789012ff",
    "020a1032547698103254769808",
    "020a1032547698103254769809",
    "020a103254769810325476980a",
    "020a10325476981032547698ff",
]
files["3F00/7F10/6F4A"] = {"records": ext}
files["3F00/7F10/6F4B"] = {"records": ["020254f6ffffffffffffffffff"] + ["ff" * 13] * 4}
if args.reset_write or args.verify_reset_write or args.verify_lost_extension:
    files["3F00/7F20/6F38"] = {"data": "ff3fff0f00003003000f"}
    records[2:] = ["ff" * 28] * 248
    records[2] = contact("42", long_number, 1)
    ext[:] = ["ff" * 13] * 10
    if args.verify_reset_write:
        records[0] = "41" + "ff" * 13 + "0b9121436587092143658709ff03"
    if args.verify_reset_write or args.verify_lost_extension:
        ext[2] = "0201f9ffffffffffffffffffff"
if args.fdn_shared or args.verify_fdn_shared:
    files["3F00/7F10/6F3A"]["access_when_invalidated"] = True
if args.verify_fdn_shared:
    records[0] = "411b14" + "ff" * 11 + "0381ba05" + "ff" * 10
if args.fdn_active or args.verify_fdn_active or args.fdn_shared or args.verify_fdn_shared:
    files["3F00/7F10/6F3A"]["invalidated"] = True
if args.fdn_only:
    files["3F00/7F20/6F38"] = {"data": "f33fff0f00003003000c"}
if args.clear or args.verify_clear:
    records[0] = contact("43", "81 21")[:-4] + "01ff"
    files["3F00/7F10/6F44"] = {"records": [contact("4c", long_number, 1)] + ["ff" * 28] * 9}
if args.extensions or args.verify_extensions:
    records[4] = records[6] = records[247] = "ff" * 28
    ext[2] = "020111ffffffffffffffffffff"
    ext[4] = "ff" * 13
    files["3F00/7F10/6F44"] = {"records": ["ff" * 28] * 9 + [contact("4c", long_number, 3)]}
if args.write or args.verify:
    records[248] = records[248][:-4] + "0101"
    records[10:248] = [contact("41", "81 21")] * 238
if args.verify:
    records[0] = "80041c04380440" + "ff" * 7 + "039121f3" + "ff" * 10
    records[1] = "ff" * 28
    records[9] = "411b14" + "ff" * 11 + "0381ba05" + "ff" * 10
if args.verify_extensions:
    records[0] = "41" + "ff" * 13 + "0b9121436587092143658709ff05"
    records[1] = "41" + "ff" * 13 + "0b9121436587092143658709ff01"
    records[248] = "ff" * 28
    ext[0] = "020a1032547698103254769804"
    ext[3] = "020221f3ffffffffffffffffff"
    ext[4] = "0201f9ffffffffffffffffffff"
if args.verify_clear:
    records[:] = ["ff" * 28] * 250
if args.verify_fdn_write:
    fdn = files["3F00/7F10/6F3B"]["records"]
    fdn[0] = "ff" * 28
    fdn[2] = contact("41", "81 21 43 65 87 09 21 43 65 87 09", 2)
    files["3F00/7F10/6F4B"]["records"][1] = "02012d" + "ff" * 10
storage_path = args.verify_fdn_shared or args.verify_lost_extension or args.verify_reset_write or args.verify_fdn_write or args.verify or args.verify_extensions or args.verify_clear or args.verify_fdn_active or args.verify_fdn_inactive
if storage_path:
    with open(storage_path) as storage:
        saved = json.load(storage)["files"]
    for path, expected in files.items():
        if "records" not in expected:
            continue
        if args.verify_fdn_active or args.verify_fdn_inactive or args.verify_fdn_write or args.verify_fdn_shared:
            if saved[path].get("access_when_invalidated", False) != expected.get("access_when_invalidated", False):
                raise SystemExit(f"Unexpected access flag in {path}")
            if saved[path]["invalidated"] != expected.get("invalidated", False):
                raise SystemExit(f"Unexpected validity flag in {path}")
        if [value.lower() for value in saved[path]["records"]] != expected["records"]:
            raise SystemExit(f"Unexpected record contents in {path}")
    count = sum(len(file["records"]) for file in files.values() if "records" in file)
    print(f"Verified {count} persisted phonebook and extension records")
else:
    json.dump({"chv1": chv, "chv2": chv, "files": files}, sys.stdout)
