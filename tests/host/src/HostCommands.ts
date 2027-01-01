import type { AsyncSerialPort } from "@sie-js/serial";

import type { Emulator } from "./Emulator.ts";
import { checkUsbExchange } from "./usbExchange.ts";

const PREFIX = "# HOST-CMD: ";
/** The speed of HostLink on the phone. A PTY accepts any speed, so only a phone notices a wrong one. */
const LINK_SPEED = 115200;
const HANDSHAKE_MS = 50;
const HANDSHAKE_TRIES = 100;
const TRANSFER_TIMEOUT_MS = 5000;
const INTERVAL_TOLERANCE = 0.02;
const REQUEST = "?";
const ANSWER = "!";
const READY = "R";
const ACCEPTED = "K";
const REJECTED = "N";

/** Performs the commands that the tests print. */
export class HostCommands {
	readonly #port: AsyncSerialPort;
	readonly #emulator: Emulator | undefined;
	readonly #startsFromFlash: boolean;
	readonly #selectedTests: string[];
	readonly #offeredTests = new Set<string>();
	#intervalStart: number | undefined;

	/** Without an emulator the port belongs to a phone. An empty selection means every test. */
	constructor(
		port: AsyncSerialPort,
		emulator: Emulator | undefined,
		startsFromFlash: boolean,
		selectedTests: string[]
	) {
		this.#port = port;
		this.#emulator = emulator;
		this.#startsFromFlash = startsFromFlash;
		this.#selectedTests = selectedTests;
	}

	/** The selected tests that the image has not offered to run. */
	get missingTests() {
		return this.#selectedTests.filter(test => !this.#offeredTests.has(test));
	}

	/** Runs the command of an output line, if it has one. Returns a description of the problem if it failed. */
	async run(line: string) {
		const receivedAt = performance.now();
		if (!line.startsWith(PREFIX))
			return undefined;
		const [name, ...args] = line.slice(PREFIX.length).split(" ");
		const text = (index: number) => {
			const value = args[index];
			if (!value)
				throw new Error(`argument ${index + 1} is missing: ${line}`);
			return value;
		};
		const number = (index: number) => {
			const value = Number(text(index));
			if (Number.isNaN(value))
				throw new Error(`argument ${index + 1} is not a number: ${line}`);
			return value;
		};

		switch (name) {
			case "RUN": {
				const test = text(0);
				this.#offeredTests.add(test);
				return this.#answer(this.#selectedTests.length == 0 || this.#selectedTests.includes(test));
			}
			case "IS_EMULATOR":
				return this.#control(async () => {});
			case "STARTS_FROM_FLASH":
				return this.#answer(this.#startsFromFlash);
			case "SIM_ATR":
				return this.#control(emulator => emulator.setSimAnswer(text(0)));
			case "KEY_PRESS":
				return this.#control(emulator => emulator.pressKey(text(0)));
			case "KEY_DOWN":
				return this.#control(emulator => emulator.setKeyDown(text(0), true));
			case "KEY_UP":
				return this.#control(emulator => emulator.setKeyDown(text(0), false));
			case "SLIDER": {
				const state = text(0);
				if (state != "open" && state != "closed")
					throw new Error(`SLIDER needs open or closed: ${line}`);
				return this.#control(emulator => emulator.setSliderOpen(state == "open"));
			}
			case "CHARGER": {
				const state = text(0);
				if (state != "on" && state != "off")
					throw new Error(`CHARGER needs on or off: ${line}`);
				return this.#control(emulator => emulator.setChargerConnected(state == "on"));
			}
			case "ACCESSORY": {
				/* The answer goes first, because the serial line is dead without the cable. */
				const problem = await this.#control(async () => {});
				if (!problem)
					await this.#emulator?.replaceCable(text(0), number(1));
				return problem;
			}
			case "USB_EXCHANGE": {
				const problem = await this.#control(async () => {});
				if (problem || !this.#emulator)
					return problem;
				const emulator = this.#emulator;
				const usbPort = emulator.usbPort;
				await emulator.plugUsbCable();
				return describeFailure(checkUsbExchange(usbPort, () => emulator.plugDataCable()));
			}
			case "SCREEN_COLOR": {
				const color = Number(`0x${text(0)}`);
				const rectangle = { left: number(1), top: number(2), right: number(3), bottom: number(4) };
				const isShown = await this.#emulator?.waitForColor(color, rectangle);
				return this.#answer(isShown ?? false);
			}
			case "UART_EXCHANGE":
				return exchange(this.#port, number(0), generatePayload(number(1), number(2)));
			case "INTERVAL_START":
				this.#intervalStart = receivedAt;
				return undefined;
			case "INTERVAL_END":
				if (this.#intervalStart === undefined)
					throw new Error("INTERVAL_END needs INTERVAL_START");
				return checkInterval(receivedAt - this.#intervalStart, number(0));
			default:
				throw new Error(`unknown host command: ${line}`);
		}
	}

	/** Runs an action that only the emulator can do. A phone gets a refusal. */
	async #control(action: (emulator: Emulator) => Promise<void>) {
		if (this.#emulator)
			await action(this.#emulator);
		return this.#answer(this.#emulator !== undefined);
	}

	async #answer(isAccepted: boolean) {
		return withSpeed(this.#port, LINK_SPEED, async () => {
			if (!await connect(this.#port))
				return "the test did not open its port";
			await this.#port.write(isAccepted ? ACCEPTED : REJECTED);
			await this.#port.drain();
			return undefined;
		});
	}
}

async function describeFailure(action: Promise<void>) {
	try {
		await action;
		return undefined;
	} catch (error) {
		return error instanceof Error ? error.message : String(error);
	}
}

function checkInterval(measuredMs: number, expectedMs: number) {
	if (Math.abs(measuredMs - expectedMs) <= expectedMs * INTERVAL_TOLERANCE)
		return undefined;
	return `the interval took ${measuredMs.toFixed(0)} ms instead of ${expectedMs} ms`;
}

/** Runs the action at another speed of the port and returns to the speed of the debug output. */
async function withSpeed<T>(port: AsyncSerialPort, baudRate: number, action: () => Promise<T>) {
	const debugBaudRate = port.baudRate;
	await port.update({ baudRate });
	try {
		return await action();
	} finally {
		await port.update({ baudRate: debugBaudRate });
	}
}

/** Sends the payload at the given rate and expects the same data back. */
async function exchange(port: AsyncSerialPort, baudRate: number, payload: Buffer) {
	return withSpeed(port, baudRate, async () => {
		if (!await connect(port))
			return "the test did not open its port";
		await port.write(payload);
		const received = await port.read(payload.length, TRANSFER_TIMEOUT_MS) ?? Buffer.alloc(0);
		const isAccepted = received.equals(payload);
		await port.write(isAccepted ? ACCEPTED : REJECTED);
		await port.drain();
		return isAccepted ? undefined : describeMismatch(payload, received);
	});
}

/** The test only listens after it opens the port, so the host asks until it answers. */
async function connect(port: AsyncSerialPort) {
	for (let i = 0; i < HANDSHAKE_TRIES; i++) {
		await port.write(REQUEST);
		const answer = await port.read(1, HANDSHAKE_MS);
		if (answer?.toString() == ANSWER) {
			const ready = await port.read(1, TRANSFER_TIMEOUT_MS);
			return ready?.toString() == READY;
		}
	}
	return false;
}

function generatePayload(size: number, seed: number) {
	const payload = Buffer.alloc(size);
	let state = seed;
	for (let i = 0; i < size; i++) {
		state ^= state << 13;
		state ^= state >>> 17;
		state ^= state << 5;
		payload[i] = state & 0xFF;
	}
	return payload;
}

function describeMismatch(expected: Buffer, received: Buffer) {
	if (received.length != expected.length)
		return `received ${received.length} of ${expected.length} bytes`;
	const offset = expected.findIndex((byte, i) => byte != received[i]);
	return `byte ${offset}: expected ${expected[offset]}, received ${received[offset]}`;
}
