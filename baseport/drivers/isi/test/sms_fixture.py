import json
import sys


def record(data):
    return bytes.fromhex(data).ljust(176, b"\xff").hex()


records = [record("00")] * 20
records[0] = record("03 03912143 00 04916587 0000 62216121436500 08 41e19058341e91")
records[1] = record("07 00 11 2a 04916587 0004 aa 02 4142")
report = "01 00 02 2a 04916587 62216121436500 62216121536500 20"
records[2] = record(report + " 07 00 04 02 4142")
records[3] = record("03 00 00 04916587 0004 62216121436500 ff")
records[5] = record("03 03912143 00 04916587 0000 62126121436500 08 41e19058341e91")
records[6] = record("01 00 02 2a 04916587 62216121436500 62209221536500 00")
records[7] = record("03 00 00 04916587 0004 62216121a36500 01 41")
records[8] = "03" + records[1][2:]
records[9] = "05" + records[0][2:]
records[10] = "07" + records[2][2:]
records[19] = record("05 00 01 07 04916587 0004 8c" + "ab" * 140)

if sys.argv[1:] == ["--full"]:
    records = [records[0]] * 20

chv = {"enabled": False, "pin": "1234", "attempts": 3, "puk": "12345678", "unblock_attempts": 10}
files = {"3F00/7F10/6F3C": {"records": records}}
primary = "ff" * 14 + "fd" + "ff" * 12 + "03912143" + "ff" * 11
secondary = "ff" * 14 + "fd" + "ff" * 12 + "03916587" + "ff" * 11
unused = "ff" * 42
if sys.argv[1:] in (["--smsp"], ["--refresh-als"], ["--no-smsp"], ["--refresh"]):
    files["3F00/7F10/6F42"] = {"records": [primary, secondary, unused]}
    sst = "ff3f3f0f00003003000f" if sys.argv[1] == "--no-smsp" else "ff3fff0f00003003000f"
    files["3F00/7F20/6F38"] = {"data": sst}
if sys.argv[1:] == ["--refresh-als"]:
    files["3F00/7F40/6F9F"] = {"data": "a4"}
if sys.argv[1:] == ["--refresh"]:
    files["3F00/7F20/6F14"] = {"data": b"ABCDEFGHIJKLMNOPQRSTUVWXYZ".hex() + "ff" * 228}
    files["3F00/7F20/6F46"] = {"data": "0353696d6261" + "ff" * 11}
if len(sys.argv) == 3 and sys.argv[1] == "--verify-full":
    with open(sys.argv[2]) as storage:
        saved = json.load(storage)["files"]["3F00/7F10/6F3C"]["records"]
    if [value.lower() for value in saved] != [records[0]] * 19 + [record("07 00 11 ff 04916587 0004 aa 02 4142")]:
        raise SystemExit("Unexpected EF_SMS contents after reusing slot 20")
    print("Verified 19 unchanged EF_SMS records and SMS-SUBMIT in slot 20")
elif len(sys.argv) == 3 and sys.argv[1] == "--verify-interrupted-clear":
    with open(sys.argv[2]) as storage:
        saved = json.load(storage)["files"]["3F00/7F10/6F3C"]["records"]
    records[0] = record("00")
    if [value.lower() for value in saved] != records:
        raise SystemExit("Unexpected EF_SMS contents after interrupted clear")
    print("Verified first record erased and 19 unchanged EF_SMS records")
elif len(sys.argv) == 3 and sys.argv[1] == "--verify-smsp":
    expected = "80042f0041" + "ff" * 9 + "e0" + "038121f3" + "ff" * 8 + "04918967f5" + "ff" * 7 + "0004aa"
    with open(sys.argv[2]) as storage:
        saved = json.load(storage)["files"]
    if [value.lower() for value in saved["3F00/7F10/6F42"]["records"]] != [primary, expected, unused]:
        raise SystemExit("Unexpected EF_SMSP contents")
    if [value.lower() for value in saved["3F00/7F10/6F3C"]["records"]] != records:
        raise SystemExit("EF_SMS changed while updating EF_SMSP")
    print("Verified 3 EF_SMSP records and 20 unchanged EF_SMS records")
elif sys.argv[1:] in ([], ["--full"], ["--smsp"], ["--refresh-als"], ["--no-smsp"], ["--refresh"]):
    json.dump({"chv1": chv, "chv2": chv, "files": files}, sys.stdout)
else:
    expected = [record("00")] * 20
    expected[4] = "01" + records[0][2:]
    expected[5] = record("05 00 11 ff 04916587 0004 aa 02 4142")
    expected[6] = record(report)
    expected[11] = record("03 03912143 00 04916587 0044 62216121436500 08 41e19058341e91")
    expected[12] = record("03 03912143 00 04916587 0060 62216121436500 08 41e19058341e91")
    expected[13] = record("05 00 19 2a 04916587 0004 62216121436500 02 4142")
    expected[14] = record("05 0a91896745230189674523 09 2b 149121436587092143658709 0004 01010000000000 8c" + bytes(range(140)).hex())
    with open(sys.argv[1]) as storage:
        saved = json.load(storage)["files"]["3F00/7F10/6F3C"]["records"]
    if [value.lower() for value in saved] != expected:
        raise SystemExit("Unexpected EF_SMS contents")
    print("Verified 20 persisted EF_SMS records")
