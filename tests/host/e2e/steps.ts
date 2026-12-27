import { execFileSync } from "node:child_process";

import type { Phone } from "../src/Phone.ts";

/* The same places of the key matrix have other names on the E71 board of the emulator. */
const IS_E71 = process.env.BOARD == "siemens-e71";
export const MENU_KEY = IS_E71 ? "f5" : "f9";
const POWER_MENU_KEY = IS_E71 ? "f6" : "f5";

const START_TIMEOUT_S = 60;
const FIRST_LIGHT_TIMEOUT_S = 30;
const STARTUP_UID = 0x100058F4;
/** The first opening of Contacts takes about 15 seconds. */
const CONTACTS_TIMEOUT_S = 60;
const LIBRARY_TIMEOUT_S = 40;

/** Starts the phone after the first start: it asks no questions. */
export async function startToDesktop(phone: Phone) {
	await phone.start();
	await waitForStart(phone);
}

/**
 * Waits for the end of a start that has already reached S60.
 * S60 handles the first keys on the desktop late, the light shows when it is ready.
 */
export async function waitForStart(phone: Phone) {
	await waitForDesktop(phone, START_TIMEOUT_S);
	await phone.waitForApplicationExit(STARTUP_UID);
	await phone.waitForLights(false, FIRST_LIGHT_TIMEOUT_S);
	await phone.press("right");
	await phone.waitForLights(true, FIRST_LIGHT_TIMEOUT_S);
	await phone.press("left");
}

export async function waitForDesktop(phone: Phone, timeoutS?: number) {
	await phone.waitForText("No cal. entries for today", timeoutS);
}

export async function switchOff(phone: Phone) {
	await phone.press(POWER_MENU_KEY);
	await phone.waitForText("Switch off!");
	await phone.press("ret");
	await phone.waitForPowerOff();
}

export async function openMenu(phone: Phone) {
	await phone.press(MENU_KEY);
	await phone.waitForText("Messag.");
}

/** Opens the file manager, where the cursor is on the memory of the phone. */
export async function openFileManager(phone: Phone) {
	await openMenu(phone);
	await phone.press("down", "ret");
	await phone.waitForText("File mgr.");
	await phone.press("left", "up", "ret");
	await phone.waitForText("Installed files");
}

/** Opens the folder with the media applications, where the cursor is on Camera. */
export async function openMedia(phone: Phone) {
	await openMenu(phone);
	await phone.press("down", "right", "ret");
	await phone.waitForText("Recorder");
}

/** Opens the music player, which searches the card for tracks, and starts the only one. */
export async function playOnlyTrack(phone: Phone) {
	await openMedia(phone);
	await phone.press("up", "ret");
	await phone.waitForText("Unknw. artist", LIBRARY_TIMEOUT_S);
	await phone.press("ret");
}

export async function openContacts(phone: Phone) {
	await phone.pressSoftKey("Contacts");
	await phone.waitForText("(no contacts)", CONTACTS_TIMEOUT_S);
}

/** Opens the contacts of the SIM card from the contacts of the phone. */
export async function openSimDirectory(phone: Phone) {
	await phone.pressSoftKey("Options");
	await phone.waitForText("SIM contacts");
	await phone.press("down", "right");
	await phone.waitForText("SIM directory");
	await phone.press("ret");
}

/** Creates an MP3 file with tones of the same level. */
export function createTones(path: string, frequencies: number[], seconds: number) {
	const tones = frequencies.map(frequency => `0.15*sin(2*PI*${frequency}*t)`).join("+");
	runFfmpeg("-f", "lavfi", "-i", `aevalsrc=${tones}:s=44100:d=${seconds}`, "-ac", "2", "-b:a", "128k", path);
}

export function runFfmpeg(...args: string[]) {
	execFileSync("ffmpeg", ["-loglevel", "error", "-y", ...args]);
}
