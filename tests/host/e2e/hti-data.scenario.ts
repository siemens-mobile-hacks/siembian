import { Recording } from "../src/Recording.ts";
import type { Scenario } from "../src/Scenario.ts";
import { startToDesktop, waitForDesktop, waitForStart } from "./steps.ts";

const TONE_HZ = 1000;
const TONE_S = 1.5;
const TOLERANCE_S = 0.15;
const CONTACTS_UID = 0x101F4CCE;
const CONTACTS_TIMEOUT_S = 60;

/** The services of HTI that change the data of the phone, checked by the applications of the phone. */
const scenario: Scenario = {
	configure(runPath) {
		return { qemuArgs: Recording.getQemuArgs(runPath) };
	},

	async run(phone) {
		await startToDesktop(phone);

		await phone.hti.playTone(TONE_HZ, TONE_S);
		const recording = new Recording(phone.runPath);
		await recording.waitForEnd();
		const durationS = recording.findLongestTone(TONE_HZ);
		if (Math.abs(durationS - TONE_S) > TOLERANCE_S)
			throw new Error(`the tone lasts ${durationS.toFixed(2)} s instead of ${TONE_S} s`);

		await phone.hti.addReceivedMessage("+123", "Hello");
		await phone.waitForText("1 new message");
		await phone.pressSoftKey("Exit");
		await waitForDesktop(phone);
		await phone.press("ret");
		await phone.waitForText("Inbox");
		await phone.press("down", "ret");
		await phone.waitForText("+123");
		await phone.waitForText("Hello");
		await phone.press("f4");
		await waitForDesktop(phone);

		await phone.hti.addContact("Alice", "5551234");
		await phone.pressSoftKey("Contacts");
		await phone.waitForText("Alice", CONTACTS_TIMEOUT_S);
		await phone.waitForApplication(CONTACTS_UID);

		await phone.reboot();
		await phone.waitForApplicationExit(CONTACTS_UID);
		await waitForStart(phone);
	},
};
export default scenario;
