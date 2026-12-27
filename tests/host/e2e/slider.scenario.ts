import type { Scenario } from "../src/Scenario.ts";
import { startToDesktop } from "./steps.ts";

const DARK_TIMEOUT_S = 90;
const LIT_TIMEOUT_S = 5;

const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		await phone.setSliderOpen(false);
		await phone.waitForText("Unlock");
		await phone.press("1");
		await phone.waitForLights(false, DARK_TIMEOUT_S);

		await phone.setSliderOpen(true);
		await phone.waitForLights(true, LIT_TIMEOUT_S);
		await phone.waitForText("Contacts");
		await phone.press("1");
		await phone.waitForText("Options");
	},
};
export default scenario;
