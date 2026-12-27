import type { Scenario } from "../src/Scenario.ts";
import { switchOff, waitForDesktop } from "./steps.ts";

const FORMAT_TIMEOUT_S = 240;
const TUTORIAL_TIMEOUT_S = 40;

const scenario: Scenario = {
	async run(phone) {
		await phone.start();
		await phone.waitForText("Select current city:", FORMAT_TIMEOUT_S);
		await phone.pressSoftKey("Cancel");
		await phone.waitForText("Time:");
		await phone.press("ret");
		await phone.waitForText("Date:");
		await phone.press("ret");
		await phone.waitForText("Start Tutorial to see", TUTORIAL_TIMEOUT_S);
		await phone.pressSoftKey("No");
		await waitForDesktop(phone);
		await switchOff(phone);
	},
};
export default scenario;
