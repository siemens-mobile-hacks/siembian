import { setTimeout as delay } from "node:timers/promises";

import type { Phone } from "../src/Phone.ts";
import type { Scenario } from "../src/Scenario.ts";
import { openMenu, startToDesktop, waitForDesktop } from "./steps.ts";

const IDLE_MS = 30000;
const MIN_SLEEPS = 20;
const SLEEP_LINE = "sleep timer start";

/** An active SIM keeps the phone out of the deep sleep. */
const scenario: Scenario = {
	configure() {
		return { hasSim: false, args: ["--trace-log", "SCCU"] };
	},

	async run(phone) {
		await startToDesktop(phone);
		await openMenu(phone);
		await phone.pressSoftKey("Exit");
		await waitForDesktop(phone);
		await phone.disconnect();

		const before = countSleeps(phone);
		await delay(IDLE_MS);
		const sleeps = countSleeps(phone) - before;
		if (sleeps < MIN_SLEEPS)
			throw new Error(`an idle phone sleeps ${sleeps} times in ${IDLE_MS / 1000} s, expected at least ${MIN_SLEEPS}`);
		await openMenu(phone);
	},
};
export default scenario;

function countSleeps(phone: Phone) {
	return phone.readLog().split(SLEEP_LINE).length - 1;
}
