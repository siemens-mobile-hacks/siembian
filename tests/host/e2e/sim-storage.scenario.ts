import { readFileSync } from "node:fs";

import type { Phone } from "../src/Phone.ts";
import type { Scenario } from "../src/Scenario.ts";
import {
	createContactFile, createMessageFile, createSim, encodeMessage, ADN_FILE, SMS_FILE,
} from "../src/simStorage.ts";
import { openContacts, openSimDirectory, startToDesktop, switchOff, waitForDesktop } from "./steps.ts";

const SENDER = "+4915";
const MESSAGE = "Hello";

/** S60 cannot save a message to the SIM, so the phone deletes one that is already there. */
const scenario: Scenario = {
	configure(runPath) {
		const path = getSimPath(runPath);
		createSim(path, {
			[ADN_FILE]: createContactFile([]),
			[SMS_FILE]: createMessageFile([encodeMessage(SENDER.slice(1), MESSAGE)]),
		});
		return { args: ["--sim-storage", path] };
	},

	async run(phone) {
		await startToDesktop(phone);
		await openContacts(phone);
		await openSimDirectory(phone);
		await phone.waitForText("(no SIM contacts)");
		await phone.pressSoftKey("Options");
		await phone.waitForText("New SIM contact");
		await phone.press("ret");
		await phone.waitForText("Name:");
		await phone.hti.typeText("Carol");
		await phone.press("down");
		await phone.waitForText("Number:");
		await phone.hti.typeText("5551234");
		await phone.pressSoftKey("Done");
		await phone.waitForText("Options");
		await phone.waitForText("Carol");
		await phone.press("f4");
		await waitForDesktop(phone);

		await openSimMessages(phone);
		await phone.waitForText(MESSAGE);
		await phone.pressSoftKey("Options");
		await phone.waitForText("Delete");
		await phone.press("ret");
		await phone.pressSoftKey("Yes");
		await phone.waitForText("(no messages)");
		await phone.press("f4");
		await waitForDesktop(phone);
		await switchOff(phone);

		const sim = readFileSync(getSimPath(phone.runPath), "utf8").toUpperCase();
		if (!sim.includes(Buffer.from("Carol").toString("hex").toUpperCase()))
			throw new Error("the SIM has no new contact");

		await startToDesktop(phone);
		await openContacts(phone);
		await openSimDirectory(phone);
		await phone.waitForText("Carol");
		await phone.press("f4");
		await waitForDesktop(phone);
		await openSimMessages(phone);
		await phone.waitForText("(no messages)");
	},
};
export default scenario;

async function openSimMessages(phone: Phone) {
	await phone.press("ret");
	await phone.waitForText("Exit");
	await phone.pressSoftKey("Options");
	await phone.waitForText("SIM messages");
	await phone.press("down", "ret");
	/* An unfinished list says that it has no messages, too. */
	await phone.waitForText("Back");
}

function getSimPath(runPath: string) {
	return `${runPath}-sim.json`;
}
