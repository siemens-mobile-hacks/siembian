import type { Scenario } from "../src/Scenario.ts";
import { openMenu, startToDesktop } from "./steps.ts";

/** The modem has no network. An unanswered request to it blocks the keys of the phone. */
const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		await phone.press("5", "5", "5", "1", "2", "3", "4");
		await phone.pressSoftKey("Options");
		await phone.waitForText("Call");
		await phone.pressSoftKey("Cancel");
		await phone.press("f3");
		await phone.waitForText("Call not allowed");
		await phone.waitForText("Back");
		await openMenu(phone);
	},
};
export default scenario;
