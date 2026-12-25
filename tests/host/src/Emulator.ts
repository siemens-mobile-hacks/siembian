import { truncateSync, writeFileSync } from "node:fs";
import { setTimeout as delay } from "node:timers/promises";

import { EmulatorProcess } from "./EmulatorProcess.ts";
import type { Rectangle } from "./Screenshot.ts";

const SERIAL_TIMEOUT_MS = 10000;
const CARD_BYTES = 64 * 1024 * 1024;
const SIM_CARD = "/machine/peripheral/SIM_CARD";
const SLIDER = "/machine/peripheral/SLIDER";
const CONNECTOR = "/machine/peripheral/IO_CONNECTOR";
const DATA_CABLE = "data-cable";
const SCREEN_TIMEOUT_MS = 2000;
const SCREEN_POLL_MS = 100;
const SIM_ARGS = ["--sim-imsi", "001010123456789"];

interface EmulatorOptions {
	fullflash: string;
	/** Start of the paths of the files that belong to this run. */
	runPath: string;
	/** Puts a blank memory card into the slot. */
	hasCard: boolean;
	args: string[];
	/** The answer to reset of the SIM card at the start, as in setSimAnswer. */
	simAnswer: string;
}

export class Emulator {
	readonly serialPath: string;
	readonly #process: EmulatorProcess;

	private constructor(process: EmulatorProcess, serialPath: string) {
		this.#process = process;
		this.serialPath = serialPath;
	}

	static async start({ fullflash, runPath, hasCard, args, simAnswer }: EmulatorOptions) {
		const card = `${runPath}-card.img`;
		if (hasCard)
			createBlankFile(card);
		const process = await EmulatorProcess.start({
			fullflash,
			serial: "pty",
			runPath,
			args: [...(hasCard ? ["--sdcard", card] : []), ...SIM_ARGS, ...args],
			qemuArgs: ["-S"],
		});
		try {
			const emulator = new Emulator(process, await waitForSerial(process));
			await emulator.setSimAnswer(simAnswer);
			await process.monitor.execute("cont");
			return emulator;
		} catch (error) {
			await process.stop();
			throw error;
		}
	}

	/** Sets the answer to reset as hex digits; "none" keeps the card silent, "default" is the answer of a good card. */
	async setSimAnswer(answer: string) {
		const value = answer == "default" ? "" : answer;
		await this.#process.monitor.execute("qom-set", { path: SIM_CARD, property: "atr", value });
	}

	async setKeyDown(key: string, down: boolean) {
		await this.#process.setKeyDown(key, down);
	}

	async pressKey(key: string) {
		await this.#process.pressKey(key);
	}

	async setSliderOpen(value: boolean) {
		await this.#process.monitor.execute("qom-set", { path: SLIDER, property: "open", value });
	}

	/** Plugs another accessory in place of the data cable for a while. The serial line is dead meanwhile. */
	async replaceCable(accessory: string, durationMs: number) {
		await this.#plugAccessory(accessory);
		await delay(durationMs);
		await this.#plugAccessory(DATA_CABLE);
	}

	async waitForColor(color: number, rectangle: Rectangle) {
		const deadline = performance.now() + SCREEN_TIMEOUT_MS;
		while (performance.now() < deadline) {
			const screenshot = await this.#process.takeScreenshot();
			if (screenshot.hasColor(color, rectangle))
				return true;
			await delay(SCREEN_POLL_MS);
		}
		return false;
	}

	async stop() {
		await this.#process.stop();
	}

	async #plugAccessory(value: string) {
		await this.#process.monitor.execute("qom-set", { path: CONNECTOR, property: "accessory", value });
	}
}

async function waitForSerial(process: EmulatorProcess) {
	const deadline = performance.now() + SERIAL_TIMEOUT_MS;
	while (process.isRunning && performance.now() < deadline) {
		const serialPath = /char device redirected to (\S+)/.exec(process.readLog())?.[1];
		if (serialPath)
			return serialPath;
		await delay(50);
	}
	throw new Error(`the emulator did not open its serial port, see ${process.logPath}`);
}

function createBlankFile(path: string) {
	writeFileSync(path, "");
	truncateSync(path, CARD_BYTES);
}
