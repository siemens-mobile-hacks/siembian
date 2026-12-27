import type { HtiClient } from "./HtiClient.ts";
import { Screenshot, type Rectangle } from "./Screenshot.ts";
import { TextImage } from "./TextImage.ts";

const ECHO_SERVICE = 0x1020DEBF;
const KEY_SERVICE = 0x1020DEC1;
const SCREEN_SERVICE = 0x1020DEC3;
const FILE_SERVICE = 0x1020DEC5;
const APPLICATION_SERVICE = 0x1020DEC7;
const SYSTEM_INFORMATION_SERVICE = 0x10210CC7;
const AUDIO_SERVICE = 0x10210CCB;
const PERSONAL_DATA_SERVICE = 0x10210CCD;
const MESSAGE_SERVICE = 0x10210CCF;

const KEY_TYPE_TEXT = 0x04;
const SCREEN_CAPTURE_PART = 0x02;
const SCREEN_DRAW_TEXT = 0x13;
const FILE_STORE = 0x02;
const FILE_RETRIEVE = 0x04;
const FILE_LIST = 0x06;
const APPLICATION_LIST = 0x24;
const SYSTEM_IMEI = 0x02;
const AUDIO_PLAY_TONE = 0x03;
const PERSONAL_DATA_IMPORT_CARD = 0x01;
const MESSAGE_ADD_SMS = 0x01;
const MESSAGE_INBOX = 1;

/* TDisplayMode of Symbian. */
const COLOR_16M = 8;
const BLACK_ON_WHITE = Buffer.from([0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00]);
const FONT_BOLD = 0x01;
const FILE_PART_BYTES = 2048;
const TONE_VOLUME = 10;
const WINDOW_FLAGS_BYTES = 5;

export interface Font {
	name: string;
	height: number;
	isBold: boolean;
}

export interface Window {
	/** Zero for a window that is not an application. */
	uid: number;
	caption: string;
}

/** The commands of the HTI services that the scenarios need. */
export class HtiServices {
	readonly #client: HtiClient;

	constructor(client: HtiClient) {
		this.#client = client;
	}

	async echo(data: Buffer) {
		return await this.#client.request(ECHO_SERVICE, data);
	}

	/** Types into the focused field. */
	async typeText(text: string) {
		await this.#client.request(KEY_SERVICE, Buffer.concat([Buffer.from([KEY_TYPE_TEXT]), Buffer.from(text, "utf16le")]));
	}

	/** The right and bottom edges are not in the image. */
	async captureScreen({ left, top, right, bottom }: Rectangle) {
		const area = Buffer.alloc(8);
		[left, top, right, bottom].forEach((edge, index) => area.writeUInt16LE(edge, index * 2));
		const command = Buffer.concat([Buffer.from([SCREEN_CAPTURE_PART]), area, Buffer.from([COLOR_16M])]);
		return Screenshot.decodeBmp(await this.#client.request(SCREEN_SERVICE, command));
	}

	/** Lets the phone draw the text, so that it can be found in a screenshot. */
	async drawText(text: string, { name, height, isBold }: Font) {
		const file = await this.#client.request(SCREEN_SERVICE, Buffer.concat([
			Buffer.from([SCREEN_DRAW_TEXT, COLOR_16M, 0]),
			encodeWideText(text),
			encodeWideText(name),
			Buffer.from([height, 0, isBold ? FONT_BOLD : 0]),
			BLACK_ON_WHITE,
		]));
		return new TextImage(Screenshot.decodeBmp(file));
	}

	async writeFile(path: string, data: Buffer) {
		const size = Buffer.alloc(4);
		size.writeUInt32LE(data.length);
		await this.#client.request(FILE_SERVICE, Buffer.concat([Buffer.from([FILE_STORE]), size, encodeText(path)]));
		for (let offset = 0; offset < data.length; offset += FILE_PART_BYTES)
			await this.#client.sendData(FILE_SERVICE, data.subarray(offset, offset + FILE_PART_BYTES));
		await this.#client.receive(FILE_SERVICE);
	}

	async readFile(path: string) {
		const answer = await this.#client.request(FILE_SERVICE, encodePathCommand(FILE_RETRIEVE, path));
		const size = answer.readUInt32LE(1);
		const parts: Buffer[] = [];
		for (let received = 0; received < size; received += parts.at(-1)!.length)
			parts.push(await this.#client.receive(FILE_SERVICE));
		return Buffer.concat(parts);
	}

	/** Returns the names of the files. The folder ends with a backslash and is not empty. */
	async listFiles(folder: string) {
		const answer = await this.#client.request(FILE_SERVICE, encodePathCommand(FILE_LIST, folder));
		const names: string[] = [];
		for (let offset = 0; offset < answer.length; offset += 1 + answer.readUInt8(offset))
			names.push(answer.toString("ascii", offset + 1, offset + 1 + answer.readUInt8(offset)));
		return names;
	}

	/** Returns every window, the front one first. */
	async listWindows() {
		const answer = await this.#client.request(APPLICATION_SERVICE, Buffer.from([APPLICATION_LIST, 1, 1]));
		const windows: Window[] = [];
		let offset = 3;
		for (let count = answer.readUInt16LE(1); count > 0; count--) {
			const uid = answer.readUInt32LE(offset);
			const captionEnd = offset + 5 + answer.readUInt8(offset + 4);
			windows.push({ uid, caption: answer.toString("ascii", offset + 5, captionEnd) });
			offset = captionEnd + 1 + answer.readUInt8(captionEnd) + WINDOW_FLAGS_BYTES;
		}
		return windows;
	}

	async getImei() {
		return (await this.#client.request(SYSTEM_INFORMATION_SERVICE, Buffer.from([SYSTEM_IMEI]))).toString("ascii");
	}

	/** Returns after the end of the tone. */
	async playTone(frequency: number, seconds: number) {
		const command = Buffer.alloc(13);
		command.writeUInt8(AUDIO_PLAY_TONE, 0);
		command.writeUInt16LE(frequency, 1);
		command.writeUInt32LE(seconds * 1000000, 3);
		command.writeUInt8(TONE_VOLUME, 7);
		await this.#client.request(AUDIO_SERVICE, command);
	}

	async addContact(name: string, number: string) {
		const card = `BEGIN:VCARD\r\nVERSION:2.1\r\nN:;${name}\r\nTEL:${number}\r\nEND:VCARD\r\n`;
		const command = Buffer.concat([Buffer.from([PERSONAL_DATA_IMPORT_CARD]), Buffer.from(card, "ascii")]);
		await this.#client.request(PERSONAL_DATA_SERVICE, command);
	}

	/** Puts a new message into the inbox, as if the network had delivered it. */
	async addReceivedMessage(sender: string, text: string) {
		const isNew = 1;
		const isUnread = 1;
		await this.#client.request(MESSAGE_SERVICE, Buffer.concat([
			Buffer.from([MESSAGE_ADD_SMS]),
			encodeText(sender),
			encodeText(text),
			Buffer.from([text.length, 0]),
			Buffer.from(text, "ascii"),
			Buffer.from([isNew, isUnread, MESSAGE_INBOX]),
		]));
	}
}

function encodeText(text: string) {
	return Buffer.concat([Buffer.from([text.length]), Buffer.from(text, "ascii")]);
}

function encodeWideText(text: string) {
	return Buffer.concat([Buffer.from([text.length]), Buffer.from(text, "utf16le")]);
}

function encodePathCommand(command: number, path: string) {
	return Buffer.concat([Buffer.from([command]), encodeText(path)]);
}
