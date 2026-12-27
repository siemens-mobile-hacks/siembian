import type { Phone } from "../src/Phone.ts";
import { copyToCard, createCard } from "../src/memoryCard.ts";
import { Recording } from "../src/Recording.ts";
import type { Scenario } from "../src/Scenario.ts";
import { createTones, playOnlyTrack, startToDesktop } from "./steps.ts";

const BANDS_HZ = [100, 1000, 6000];
const TRACK_S = 90;
const MEASURE_S = 1;
/** The preset raises the bass against the middle by about 3 times. */
const MIN_BASS_GAIN = 2;
const MIN_REST_GAIN = 0.7;
const TOLERANCE = 0.03;

const scenario: Scenario = {
	configure(runPath) {
		const card = `${runPath}-card.img`;
		createCard(card);
		createTones(`${runPath}-tones.mp3`, BANDS_HZ, TRACK_S);
		copyToCard(card, `${runPath}-tones.mp3`, "TONES.MP3");
		return { card, qemuArgs: Recording.getQemuArgs(runPath) };
	},

	async run(phone) {
		const recording = new Recording(phone.runPath);
		await startToDesktop(phone);
		await playOnlyTrack(phone);
		await recording.measureNext(BANDS_HZ, MEASURE_S);
		const plain = await recording.measureNext(BANDS_HZ, MEASURE_S);

		await phone.pressSoftKey("Options");
		await phone.waitForText("Equaliser");
		await phone.press("down", "down", "down", "down", "down", "ret");
		await phone.waitForText("Bass booster");
		await phone.press("down", "down");
		await activatePreset(phone);
		const boosted = await recording.measureNext(BANDS_HZ, MEASURE_S);
		const gains = boosted.map((level, band) => level / plain[band]!);
		if (gains[0]! / gains[1]! < MIN_BASS_GAIN || gains.some(gain => gain < MIN_REST_GAIN))
			throw new Error(`"Bass booster" changes the bands ${BANDS_HZ.join(", ")} Hz by ${format(gains)}`);

		await phone.press("up", "up");
		await activatePreset(phone);
		const restored = await recording.measureNext(BANDS_HZ, MEASURE_S);
		if (restored.some((level, band) => Math.abs(level / plain[band]! - 1) > TOLERANCE))
			throw new Error(`"Default" plays ${format(restored)} instead of ${format(plain)}`);
	},
};
export default scenario;

async function activatePreset(phone: Phone) {
	await phone.pressSoftKey("Options");
	await phone.waitForText("Activate");
	await phone.press("ret");
	await phone.pressSoftKey("Options");
	await phone.waitForText("New preset");
	await phone.pressSoftKey("Cancel");
}

function format(values: number[]) {
	return values.map(value => value.toFixed(2)).join(", ");
}
