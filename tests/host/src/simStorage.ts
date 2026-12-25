import { writeFileSync } from "node:fs";

const PIN = { pin: "1234", attempts: 3, puk: "12345678", unblock_attempts: 10 };
const ADN_RECORDS = 250;
const ADN_RECORD_BYTES = 28;

/** Writes the SIM card that t_simdata and t_phonebook expect. */
export function createSimStorage(path: string) {
	writeFileSync(path, JSON.stringify({
		chv1: { ...PIN, enabled: false },
		chv2: PIN,
		files: {
			"3F00/7F10/6F3A": { invalidated: false, records: createContacts() },
			"3F00/7F20/6F11": transparent("5555"),
			"3F00/7F20/6F13": transparent("5555"),
			"3F00/7F20/6F14": transparent(`${Buffer.from("Simba").toString("hex")}FFFF`),
			"3F00/7F20/6F15": transparent("0188"),
			"3F00/7F20/6F46": transparent(`01${Buffer.from("Simba Mobile").toString("hex")}FFFFFFFF`),
		},
	}));
}

/** The first contact has a Cyrillic name of three letters in the compressed form of GSM 11.11 and +491234567890. */
function createContacts() {
	const name = "81030896C3BA".padEnd(28, "F");
	const number = "0791".concat("942143658709").padEnd(28, "F");
	const empty = "FF".repeat(ADN_RECORD_BYTES);
	return [name + number, ...Array<string>(ADN_RECORDS - 1).fill(empty)];
}

function transparent(data: string) {
	return { invalidated: false, data };
}
