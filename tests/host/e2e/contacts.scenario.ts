import { createContactFile, createSim, encodeContact, ADN_FILE } from "../src/simStorage.ts";
import type { Scenario } from "../src/Scenario.ts";
import { openContacts, openSimDirectory, startToDesktop } from "./steps.ts";

const scenario: Scenario = {
	configure(runPath) {
		const path = `${runPath}-sim.json`;
		createSim(path, {
			[ADN_FILE]: createContactFile([encodeContact("Alice", "491234567890"), encodeContact("Bob", "4998765432")]),
		});
		return { args: ["--sim-storage", path] };
	},

	async run(phone) {
		await startToDesktop(phone);
		await openContacts(phone);
		await openSimDirectory(phone);
		await phone.waitForText("Alice");
		await phone.press("ret");
		await phone.waitForText("+491234567890");
	},
};
export default scenario;
