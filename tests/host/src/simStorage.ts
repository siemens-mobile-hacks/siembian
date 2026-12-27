import { writeFileSync } from "node:fs";

export const ADN_FILE = "3F00/7F10/6F3A";
export const SMS_FILE = "3F00/7F10/6F3C";

const PIN = { pin: "1234", attempts: 3, puk: "12345678", unblock_attempts: 10 };
const ADN_RECORDS = 250;
const ADN_RECORD_BYTES = 28;
const ADN_NAME_BYTES = 14;
const INTERNATIONAL_NUMBER = 0x91;
const SMS_RECORDS = 20;
const SMS_RECORD_BYTES = 176;

interface SimFile {
	invalidated: boolean;
	data?: string;
	records?: string[];
}

/** Writes the SIM card that t_simdata and t_phonebook expect. */
export function createTestSim(path: string) {
	createSim(path, {
		[ADN_FILE]: createContactFile([createCompressedContact()]),
		"3F00/7F20/6F11": transparent("5555"),
		"3F00/7F20/6F13": transparent("5555"),
		"3F00/7F20/6F14": transparent(`${Buffer.from("Simba").toString("hex")}FFFF`),
		"3F00/7F20/6F15": transparent("0188"),
		"3F00/7F20/6F46": transparent(`01${Buffer.from("Simba Mobile").toString("hex")}FFFFFFFF`),
	});
}

/** Writes a SIM card that asks for no PIN. The files that are not given have their default contents. */
export function createSim(path: string, files: Record<string, SimFile>) {
	writeFileSync(path, JSON.stringify({ chv1: { ...PIN, enabled: false }, chv2: PIN, files }));
}

export function createContactFile(contacts: string[]): SimFile {
	return createRecordFile(contacts, ADN_RECORDS, ADN_RECORD_BYTES);
}

export function createMessageFile(messages: string[]): SimFile {
	return createRecordFile(messages, SMS_RECORDS, SMS_RECORD_BYTES);
}

/** The number is international and has an even count of digits. */
export function encodeContact(name: string, digits: string) {
	const record = Buffer.alloc(ADN_RECORD_BYTES, 0xFF);
	record.write(name, 0, "ascii");
	const number = swapDigits(digits);
	record[ADN_NAME_BYTES] = 1 + number.length;
	record[ADN_NAME_BYTES + 1] = INTERNATIONAL_NUMBER;
	number.copy(record, ADN_NAME_BYTES + 2);
	return record.toString("hex").toUpperCase();
}

/** Encodes a received and read message of 16 December 2026 as in GSM 11.11 and 03.40. */
export function encodeMessage(sender: string, text: string) {
	const record = Buffer.alloc(SMS_RECORD_BYTES, 0xFF);
	const userData = Buffer.from(text, "utf16le").swap16();
	Buffer.concat([
		Buffer.from([0x01]),
		Buffer.from([0x07, INTERNATIONAL_NUMBER]), swapDigits("491234567890"),
		Buffer.from([0x04]),
		Buffer.from([sender.length, INTERNATIONAL_NUMBER]), swapDigits(sender),
		Buffer.from([0x00, 0x08]), swapDigits("26121610000000"),
		Buffer.from([userData.length]), userData,
	]).copy(record);
	return record.toString("hex").toUpperCase();
}

/** A Cyrillic name of three letters in the compressed form of GSM 11.11 and +491234567890. */
function createCompressedContact() {
	const name = "81030896C3BA".padEnd(28, "F");
	const number = "0791".concat("942143658709").padEnd(28, "F");
	return name + number;
}

function createRecordFile(records: string[], count: number, recordBytes: number): SimFile {
	const empty = Array<string>(count - records.length).fill("FF".repeat(recordBytes));
	return { invalidated: false, records: [...records, ...empty] };
}

function swapDigits(digits: string) {
	return Buffer.from(digits.replace(/(.)(.)/g, "$2$1"), "hex");
}

function transparent(data: string): SimFile {
	return { invalidated: false, data };
}
