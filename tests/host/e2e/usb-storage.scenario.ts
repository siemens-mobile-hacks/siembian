import { readFileSync, writeFileSync } from "node:fs";

import { copyToCard, createCard } from "../src/memoryCard.ts";
import type { Phone } from "../src/Phone.ts";
import type { Scenario } from "../src/Scenario.ts";
import { SECTOR_SIZE, UsbStorage } from "../src/UsbStorage.ts";
import { startToDesktop } from "./steps.ts";

const NAME = "DATA.BIN";
const FILE_SECTORS = 65;
const CARD_RETURN_TIMEOUT_S = 30;

const scenario: Scenario = {
	configure(runPath) {
		const card = `${runPath}-card.img`;
		createCard(card);
		writeFileSync(`${runPath}-data.bin`, createData(1));
		copyToCard(card, `${runPath}-data.bin`, NAME);
		return { card };
	},

	async run(phone) {
		await startToDesktop(phone);
		if (!(await phone.hti.readFile(`E:\\${NAME}`)).equals(createData(1)))
			throw new Error("the phone reads another file than the card has");

		await phone.plugUsbCable("Data transfer", "OK", "Continue?", "activated");
		await phone.waitForText("Data transfer");
		await phone.press("down");
		await phone.pressSoftKey("OK");
		await phone.waitForText("Continue?");
		await phone.pressSoftKey("OK");
		await phone.waitForText("activated");
		await replaceFile(phone);

		await phone.plugDataCable();
		const isReplaced = await phone.waitFor(CARD_RETURN_TIMEOUT_S,
			() => phone.hti.readFile(`E:\\${NAME}`).then(data => data.equals(createData(2)), () => false));
		if (!isReplaced)
			throw new Error("the phone does not see the file that the computer has written");
	},
};
export default scenario;

/** Overwrites the file on the card as a computer does over USB. */
async function replaceFile(phone: Phone) {
	const card = readFileSync(`${phone.runPath}-card.img`);
	const offset = card.indexOf(createData(1));
	if (offset < 0)
		throw new Error("the file is not in one piece on the card");
	const first = offset / SECTOR_SIZE;
	const storage = await UsbStorage.connect(phone.usbPort);
	try {
		const capacity = await storage.readCapacity();
		if (capacity != card.length / SECTOR_SIZE)
			throw new Error(`the USB disk has ${capacity} sectors, the card has ${card.length / SECTOR_SIZE}`);
		if (!(await storage.readSectors(first, FILE_SECTORS)).equals(createData(1)))
			throw new Error("the USB disk reads other data than the card has");
		await storage.writeSectors(first, createData(2));
	} finally {
		/* The emulator resets the bus when the connection closes, so the cable goes first. */
		await phone.unplugCable();
		storage.close();
	}
}

function createData(seed: number) {
	return Buffer.from(Array.from({ length: FILE_SECTORS * SECTOR_SIZE }, (_, i) => (i * 7 + (i >> 8) + seed) & 0xFF));
}
