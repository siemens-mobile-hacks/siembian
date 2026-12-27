import { createCard, readFromCard } from "../src/memoryCard.ts";
import type { Scenario } from "../src/Scenario.ts";
import { openContacts, startToDesktop } from "./steps.ts";

const ECHO_SIZES = [1, 2, 255, 4095, 4096, 4097, 10000];
const ECHO_REPEATS = 100;
const FILE_BYTES = 20000;
const PART = { left: 0, top: 296, right: 100, bottom: 320 };
const CONTACTS_UID = 0x101F4CCE;
const IMEI = /^\d{15}$/;

/** The other scenarios believe HTI, so each of its services is compared with what the host sees by itself. */
const scenario: Scenario = {
	configure(runPath) {
		const card = getCardPath(runPath);
		createCard(card);
		return { card };
	},

	async run(phone) {
		await startToDesktop(phone);

		for (const size of [...ECHO_SIZES, ...Array<number>(ECHO_REPEATS).fill(1)]) {
			const data = createData(size);
			const answer = await phone.hti.echo(data);
			if (!answer.equals(data))
				throw new Error(`Echo returns ${answer.length} other bytes for ${size}`);
		}

		const part = await phone.hti.captureScreen(PART);
		if (!part.isPartOf(await phone.takeScreenshot(), PART.left, PART.top))
			throw new Error("HTI captures another screen than the panel shows");

		const imei = await phone.hti.getImei();
		if (!IMEI.test(imei))
			throw new Error(`the IMEI is "${imei}"`);

		const file = createData(FILE_BYTES);
		await phone.hti.writeFile("E:\\HTI.BIN", file);
		if (!readFromCard(getCardPath(phone.runPath), "HTI.BIN").equals(file))
			throw new Error("the card has another file than HTI has written");
		if (!(await phone.hti.readFile("E:\\HTI.BIN")).equals(file))
			throw new Error("HTI reads another file than it has written");

		await openContacts(phone);
		await phone.waitForApplication(CONTACTS_UID);
		await phone.pressSoftKey("Options");
		await phone.waitForText("New contact");
		await phone.press("ret");
		await phone.waitForText("First name:");
		await phone.hti.typeText("Alice");
		await phone.waitForText("Alice");
	},
};
export default scenario;

function getCardPath(runPath: string) {
	return `${runPath}-card.img`;
}

function createData(size: number) {
	return Buffer.from(Array.from({ length: size }, (_, index) => (index * 13 + (index >> 8)) & 0xFF));
}
