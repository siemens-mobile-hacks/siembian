import { copyToCard, createCard } from "../src/memoryCard.ts";
import { Recording } from "../src/Recording.ts";
import type { Scenario } from "../src/Scenario.ts";
import { createTones, playOnlyTrack, startToDesktop } from "./steps.ts";

const MUSIC_HZ = 1000;
const SYSTEM_HZ = 3000;
const TRACK_S = 90;
const MEASURE_S = 1;
const SYSTEM_TONE_S = 1.5;
const SYSTEM_WINDOWS = 12;
const SYSTEM_WINDOW_S = 0.2;
const MIN_SYSTEM_LEVEL = 200;
const MIN_STEP = 1.2;
const TOLERANCE = 0.05;

const scenario: Scenario = {
	configure(runPath) {
		const card = `${runPath}-card.img`;
		createCard(card);
		createTones(`${runPath}-tone.mp3`, [MUSIC_HZ], TRACK_S);
		copyToCard(card, `${runPath}-tone.mp3`, "TONE.MP3");
		return { card, qemuArgs: Recording.getQemuArgs(runPath) };
	},

	async run(phone) {
		const recording = new Recording(phone.runPath);
		const measureMusic = async () => (await recording.measureNext([MUSIC_HZ], MEASURE_S))[0]!;
		await startToDesktop(phone);
		await playOnlyTrack(phone);
		await measureMusic();
		const normal = await measureMusic();

		await phone.press("kp_add");
		await measureMusic();
		const loud = await measureMusic();
		await phone.press("kp_subtract", "kp_subtract");
		await measureMusic();
		const quiet = await measureMusic();
		if (loud < normal * MIN_STEP || quiet * MIN_STEP > normal)
			throw new Error(`the volume keys play ${loud.toFixed()} and ${quiet.toFixed()} around ${normal.toFixed()}`);

		const [windows] = await Promise.all([measureMix(recording), phone.hti.playTone(SYSTEM_HZ, SYSTEM_TONE_S)]);
		const system = Math.max(...windows.map(([, level]) => level!));
		if (system < MIN_SYSTEM_LEVEL)
			throw new Error(`the system tone over the music has a level of ${system.toFixed()}`);
		const music = [...windows.map(([level]) => level!), await measureMusic()];
		if (music.some(level => Math.abs(level / quiet - 1) > TOLERANCE))
			throw new Error(`the music changes from ${quiet.toFixed()} to ${music.map(level => level.toFixed()).join(", ")}`);
	},
};
export default scenario;

async function measureMix(recording: Recording) {
	const windows: number[][] = [];
	for (let i = 0; i < SYSTEM_WINDOWS; i++)
		windows.push(await recording.measureNext([MUSIC_HZ, SYSTEM_HZ], SYSTEM_WINDOW_S));
	return windows;
}
