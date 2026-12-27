import { copyToCard, createCard } from "../src/memoryCard.ts";
import { Recording } from "../src/Recording.ts";
import type { Scenario } from "../src/Scenario.ts";
import { createTones, playOnlyTrack, startToDesktop } from "./steps.ts";

const TONE_HZ = 1000;
const TONE_S = 5;
const TOLERANCE_S = 0.15;

const scenario: Scenario = {
	configure(runPath) {
		const card = `${runPath}-card.img`;
		createCard(card);
		createTones(`${runPath}-tone.mp3`, [TONE_HZ], TONE_S);
		copyToCard(card, `${runPath}-tone.mp3`, "TONE.MP3");
		return { card, qemuArgs: Recording.getQemuArgs(runPath) };
	},

	async run(phone) {
		await startToDesktop(phone);
		await playOnlyTrack(phone);

		const recording = new Recording(phone.runPath);
		await recording.waitForEnd();
		const durationS = recording.findLongestTone(TONE_HZ);
		if (Math.abs(durationS - TONE_S) > TOLERANCE_S)
			throw new Error(`the speaker plays ${TONE_HZ} Hz for ${durationS.toFixed(2)} s without a gap, not ${TONE_S} s`);
	},
};
export default scenario;
