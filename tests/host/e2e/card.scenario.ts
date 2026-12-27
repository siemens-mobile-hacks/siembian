import { writeFileSync } from "node:fs";

import { copyToCard, createCard } from "../src/memoryCard.ts";
import type { Scenario } from "../src/Scenario.ts";
import { openFileManager, startToDesktop, switchOff } from "./steps.ts";

const FILE = Buffer.from("Simba");
const MAX_ANSWER_S = 0.2;

const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		await openFileManager(phone);
		const startedAt = await phone.readClock();
		const isRefused = await phone.hti.readFile("E:\\NOTE.TXT").then(() => false, () => true);
		const elapsedS = await phone.readClock() - startedAt;
		if (!isRefused || elapsedS > MAX_ANSWER_S)
			throw new Error(`the empty slot ${isRefused ? "refuses" : "opens"} a file after ${elapsedS.toFixed(2)} s`);
		await phone.pressSoftKey("Exit");
		await phone.press("f4");
		await switchOff(phone);

		const card = `${phone.runPath}-card.img`;
		createCard(card);
		writeFileSync(`${phone.runPath}-note.txt`, FILE);
		copyToCard(card, `${phone.runPath}-note.txt`, "NOTE.TXT");
		phone.insertCard(card);
		await startToDesktop(phone);
		await openFileManager(phone);
		await phone.press("right");
		await phone.waitForText("NOTE.TXT");
		if (!(await phone.hti.readFile("E:\\NOTE.TXT")).equals(FILE))
			throw new Error("the phone reads another file than the card has");
	},
};
export default scenario;
