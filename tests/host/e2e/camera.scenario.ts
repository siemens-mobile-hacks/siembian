import { writeFileSync } from "node:fs";

import { createCard, listCard, readFromCard } from "../src/memoryCard.ts";
import type { Phone } from "../src/Phone.ts";
import type { Scenario } from "../src/Scenario.ts";
import { Screenshot } from "../src/Screenshot.ts";
import { openMedia, runFfmpeg, startToDesktop } from "./steps.ts";

const CAMERA_TIMEOUT_S = 30;
const SAVE_TIMEOUT_S = 30;

/** The camera sees a red left half and a blue right half. */
const scenario: Scenario = {
	configure(runPath) {
		const card = `${runPath}-card.img`;
		const picture = `${runPath}-picture.png`;
		createCard(card);
		runFfmpeg("-f", "lavfi", "-i", "color=red:s=320x480", "-f", "lavfi", "-i", "color=blue:s=320x480",
			"-filter_complex", "hstack", "-frames:v", "1", picture);
		return { card, args: ["--camera", `image:${picture}`] };
	},

	async run(phone) {
		await startToDesktop(phone);
		await openMedia(phone);
		await phone.press("ret");
		await waitForPicture(phone, "the viewfinder");
		await phone.press("ret");
		await phone.waitForText("Back", SAVE_TIMEOUT_S);
		await phone.pressSoftKey("Back");

		const card = `${phone.runPath}-card.img`;
		const name = listCard(card, "Images").find(file => file.endsWith(".jpg"));
		if (!name)
			throw new Error("the card has no picture");
		const picture = `${phone.runPath}-picture`;
		writeFileSync(`${picture}.jpg`, readFromCard(card, name));
		runFfmpeg("-i", `${picture}.jpg`, "-pix_fmt", "rgb24", `${picture}.ppm`);
		if (!isCameraPicture(Screenshot.load(`${picture}.ppm`)))
			throw new Error(`${name} does not show the red and the blue half`);

		await phone.pressSoftKey("Exit");
		await phone.waitForText("Recorder");
		await phone.press("left", "ret");
		await phone.waitForText("Streaming links");
		await phone.press("ret");
		await phone.waitForText("Graphic downl.");
		await phone.press("down", "ret");
		await phone.waitForText("1/1");
		await waitForPicture(phone, "the opened picture");
	},
};
export default scenario;

async function waitForPicture(phone: Phone, name: string) {
	if (!await phone.waitFor(CAMERA_TIMEOUT_S, async () => isCameraPicture(await phone.takeScreenshot())))
		throw new Error(`${name} does not show the red and the blue half`);
}

function isCameraPicture(image: Screenshot) {
	const y = Math.round(image.height / 2);
	const left = image.getPixel(Math.round(image.width / 4), y);
	const right = image.getPixel(Math.round(image.width * 3 / 4), y);
	return isMainly(left, 16) && isMainly(right, 0);
}

/** The shift selects the channel that has to be bright while the others are dark. */
function isMainly(color: number, shift: number) {
	return [16, 8, 0].every(channel => {
		const level = (color >> channel) & 0xFF;
		return channel == shift ? level > 0xA0 : level < 0x60;
	});
}
