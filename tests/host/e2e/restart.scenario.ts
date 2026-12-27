import type { Scenario } from "../src/Scenario.ts";
import { MENU_KEY, openMenu, startToDesktop, switchOff, waitForDesktop } from "./steps.ts";

/** A changed setting has to survive the power off. */
const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		await openMenu(phone);
		await phone.pressSoftKey("Options");
		await phone.waitForText("Change view");
		await phone.press("down", "right");
		await phone.waitForText("Grid");
		await phone.press("down", "ret");
		await phone.waitForText("Messaging");
		await phone.pressSoftKey("Exit");
		await waitForDesktop(phone);
		await switchOff(phone);

		await startToDesktop(phone);
		await phone.press(MENU_KEY);
		await phone.waitForText("Messaging");
	},
};
export default scenario;
