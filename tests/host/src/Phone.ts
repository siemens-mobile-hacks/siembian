import { setTimeout as delay } from "node:timers/promises";

import { AsyncSerialPort } from "@sie-js/serial";

import { EmulatorProcess } from "./EmulatorProcess.ts";
import { HtiClient } from "./HtiClient.ts";
import { HtiServices, type Font, type Window } from "./HtiServices.ts";
import type { TextImage } from "./TextImage.ts";

const KEY_INTERVAL_S = 0.5;
const POLL_MS = 200;
const SCREEN_TIMEOUT_S = 15;
const HTI_STOP_S = 2;
/* In the time of the host. */
const POWER_OFF_TIMEOUT_MS = 120000;
const HTI_TIMEOUT_MS = 300000;
/* The clock of the phone runs slower on a busy host and can stop while the phone sleeps. */
const MAX_SLOWDOWN = 10;
const HTI_SPEED = 115200;
const SCREEN_WIDTH = 240;
const SOFT_LABELS_TOP = 293;
const BASE_ARGS = ["--rw", "--usb-ip", "--no-usb-auto-attach", "--trace-io", "PMIC"];
/* Of the display and of the keypad. */
const LIGHTS = ["PMIC_LIGHT_PWM1", "PMIC_LIGHT_PWM2"];
const FONTS: Font[] = [
	{ name: "Nokia Sans S60", height: 18, isBold: true },
	{ name: "Nokia Sans S60", height: 14, isBold: true },
	{ name: "Nokia Sans S60", height: 16, isBold: false },
	{ name: "Nokia Sans S60", height: 13, isBold: false },
	{ name: "Nokia Sans TitleSmBd S60", height: 18, isBold: false },
	{ name: "Nokia Sans TitleSmBd S60", height: 14, isBold: false },
];

export interface PhoneOptions {
	/** Without a SIM the phone starts offline and can sleep deeply. */
	hasSim?: boolean;
	/** The image of the memory card in the slot. */
	card?: string;
	args?: string[];
	qemuArgs?: string[];
}

/** The complete phone as the user sees it: keys, the screen and the power. */
export class Phone {
	readonly fullflash: string;
	readonly runPath: string;
	readonly #options: PhoneOptions;
	#card: string | undefined;
	readonly #textImages = new Map<string, TextImage[]>();
	#process: EmulatorProcess | undefined;
	#port: AsyncSerialPort | undefined;
	#client: HtiClient | undefined;
	#hti: HtiServices | undefined;

	/** The phone writes to the fullflash. */
	constructor(fullflash: string, runPath: string, options: PhoneOptions) {
		this.fullflash = fullflash;
		this.runPath = runPath;
		this.#options = options;
		this.#card = options.card;
	}

	get hti() {
		if (!this.#hti)
			throw new Error("the phone has no HTI link");
		return this.#hti;
	}

	/** Switches the phone on and waits for HTI, which starts with S60. */
	async start() {
		const { hasSim = true, args = [], qemuArgs = [] } = this.#options;
		this.#process = await EmulatorProcess.start({
			fullflash: this.fullflash,
			serial: "pty",
			runPath: this.runPath,
			hasSim,
			args: [...BASE_ARGS, ...(this.#card ? ["--sdcard", this.#card] : []), ...args],
			qemuArgs,
		});
		const port = new AsyncSerialPort({ path: await this.#process.waitForSerial(), baudRate: HTI_SPEED, hupcl: false });
		await port.open();
		this.#port = port;
		const client = new HtiClient(port);
		await client.connect(HTI_TIMEOUT_MS);
		this.#client = client;
		this.#hti = new HtiServices(client);
	}

	/** Restarts the phone through HTI and waits until HTI answers again. */
	async reboot() {
		const client = this.#client;
		if (!client)
			throw new Error("the phone has no HTI link");
		await this.#getRunning().waitForRestart(() => client.reboot());
		await client.connect(HTI_TIMEOUT_MS);
	}

	/** The phone finds the card at its next start: the slot has no contact that tells of a change. */
	insertCard(path: string) {
		if (this.#process)
			throw new Error("the phone is on");
		this.#card = path;
	}

	async setSliderOpen(value: boolean) {
		await this.#getRunning().setSliderOpen(value);
	}

	/** Returns the time of the phone in seconds. */
	async readClock() {
		return await this.#getRunning().readClock() / 1e6;
	}

	/** Repeats the check until it returns a result. Returns undefined after this time of the phone. */
	async waitFor<T>(timeoutS: number, check: () => Promise<T> | T) {
		const start = await this.readClock();
		const hostDeadline = performance.now() + timeoutS * MAX_SLOWDOWN * 1000;
		for (;;) {
			const result = await check();
			if (result)
				return result;
			if (await this.readClock() - start > timeoutS || performance.now() > hostDeadline)
				return undefined;
			await delay(POLL_MS);
		}
	}

	/** Lets this time of the phone pass. */
	async wait(seconds: number) {
		await this.waitFor(seconds, () => false);
	}

	async press(...keys: string[]) {
		for (const key of keys) {
			await this.wait(KEY_INTERVAL_S);
			await this.#getRunning().pressKey(key);
		}
	}

	/** Waits for the label above a soft key and presses this key. */
	async pressSoftKey(label: string) {
		const { left } = await this.waitForText(label, SCREEN_TIMEOUT_S, SOFT_LABELS_TOP);
		await this.press(left < SCREEN_WIDTH / 2 ? "f1" : "f2");
	}

	/** Waits until the text is on the screen in one of the fonts of S60, not above the given row. Returns its corner. */
	async waitForText(text: string, timeoutS = SCREEN_TIMEOUT_S, top = 0) {
		const images = await this.#drawText(text);
		const corner = await this.waitFor(timeoutS, async () => {
			const screenshot = await this.takeScreenshot();
			for (const image of images) {
				const found = screenshot.findText(image, top);
				if (found)
					return found;
			}
			return undefined;
		});
		if (!corner)
			throw new Error(`"${text}" is not on the screen`);
		return corner;
	}

	/** Waits until the application is in front of the others. */
	async waitForApplication(uid: number, timeoutS = SCREEN_TIMEOUT_S) {
		let front: Window | undefined;
		const isInFront = await this.waitFor(timeoutS, async () => {
			front = (await this.hti.listWindows()).find(window => window.uid != 0);
			return front?.uid == uid;
		});
		if (!isInFront) {
			const name = front ? `0x${front.uid.toString(16)} "${front.caption}"` : "no application";
			throw new Error(`0x${uid.toString(16)} is not in front, but ${name} is`);
		}
	}

	async waitForApplicationExit(uid: number) {
		const hasExited = await this.waitFor(SCREEN_TIMEOUT_S,
			async () => (await this.hti.listWindows()).every(window => window.uid != uid));
		if (!hasExited)
			throw new Error(`the application 0x${uid.toString(16)} still runs`);
	}

	/**
	 * Stops HTI and unplugs the data cable, both of which keep the phone awake.
	 * Only the texts that the phone has already shown can be found after this.
	 */
	async disconnect() {
		await this.#client?.stopServer();
		await this.wait(HTI_STOP_S);
		this.#client = undefined;
		this.#hti = undefined;
		await this.unplugCable();
	}

	/** Replaces the data cable, so HTI rests and only the given texts can be found until the data cable is back. */
	async plugUsbCable(...texts: string[]) {
		for (const text of texts)
			await this.#drawText(text);
		await this.#getRunning().setAccessory("usb-cable");
	}

	async unplugCable() {
		await this.#getRunning().setAccessory("none");
	}

	async plugDataCable() {
		await this.#getRunning().setAccessory("data-cable");
	}

	/** The local port of the USB/IP server that offers the USB of the phone. */
	get usbPort() {
		return this.#getRunning().usbPort;
	}

	/** Waits until the phone has switched itself off. */
	async waitForPowerOff() {
		const deadline = performance.now() + POWER_OFF_TIMEOUT_MS;
		while (this.#process?.isRunning) {
			if (performance.now() > deadline)
				throw new Error("the phone is still on");
			await delay(POLL_MS);
		}
		await this.stop();
	}

	async takeScreenshot() {
		return await this.#getRunning().takeScreenshot();
	}

	/** Waits until the display and the keypad are both lit or both dark. */
	async waitForLights(isLit: boolean, timeoutS: number) {
		const isReached = await this.waitFor(timeoutS, () => this.#readLights().every(level => level > 0 == isLit));
		if (!isReached)
			throw new Error(`the lights are at ${this.#readLights().join(" and ")}, not ${isLit ? "lit" : "dark"}`);
	}

	readLog() {
		return this.#getRunning().readLog();
	}

	async stop() {
		this.#client = undefined;
		this.#hti = undefined;
		await this.#port?.close();
		this.#port = undefined;
		await this.#process?.stop();
		this.#process = undefined;
	}

	async #drawText(text: string) {
		let images = this.#textImages.get(text);
		if (!images) {
			images = [];
			for (const font of FONTS)
				images.push(await this.hti.drawText(text, font));
			this.#textImages.set(text, images);
		}
		return images;
	}

	#readLights() {
		const log = this.readLog();
		return LIGHTS.map(light => {
			const writes = [...log.matchAll(new RegExp(`${light}\\): LEVEL\\((0x[0-9A-F]+)\\)`, "g"))];
			return Number(writes.at(-1)?.[1] ?? 0);
		});
	}

	#getRunning() {
		if (!this.#process?.isRunning)
			throw new Error("the phone is off");
		return this.#process;
	}
}
