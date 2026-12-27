import type { Scenario } from "../src/Scenario.ts";
import { openMedia, startToDesktop } from "./steps.ts";

const FOLDER = "C:\\Data\\Sounds\\Digital\\";
const RECORD_S = 3;
const TOLERANCE_S = 1.5;
const AMR_HEADER = Buffer.from("#!AMR\n");
const AMR_FRAME_S = 0.02;
/** The sizes of the frames of AMR-NB with their header, by the frame type. */
const AMR_FRAME_BYTES = [13, 14, 16, 18, 20, 21, 27, 32, 6];

/** The microphone hears nothing in QEMU, so only the length of the clip is known. */
const scenario: Scenario = {
	async run(phone) {
		await startToDesktop(phone);
		await openMedia(phone);
		await phone.press("right", "ret");
		await phone.waitForText("Exit");
		await phone.press("ret");
		const startedAt = await phone.readClock();
		await phone.waitForText("Recording");
		await phone.wait(RECORD_S);
		await phone.pressSoftKey("Stop");
		const expectedS = await phone.readClock() - startedAt;
		await phone.waitForText("Options");

		const [name] = await phone.hti.listFiles(FOLDER);
		const lengthS = getAmrLength(await phone.hti.readFile(`${FOLDER}${name}`));
		if (Math.abs(lengthS - expectedS) > TOLERANCE_S)
			throw new Error(`the clip has ${lengthS.toFixed(1)} s instead of ${expectedS.toFixed(1)} s`);

		await phone.press("ret");
		await phone.waitForText("Playing");
		await phone.waitForText("Options", expectedS * 2);
	},
};
export default scenario;

function getAmrLength(file: Buffer) {
	if (!file.subarray(0, AMR_HEADER.length).equals(AMR_HEADER))
		throw new Error("the clip is not an AMR file");
	let frames = 0;
	for (let offset = AMR_HEADER.length; offset < file.length; frames++) {
		const type = (file[offset]! >> 3) & 0x0F;
		const size = AMR_FRAME_BYTES[type];
		if (!size)
			throw new Error(`frame ${frames} of the clip has the unknown type ${type}`);
		offset += size;
	}
	return frames * AMR_FRAME_S;
}
