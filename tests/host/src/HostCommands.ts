import type { AsyncSerialPort } from "@sie-js/serial";

const PREFIX = "# HOST-CMD: ";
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
	#intervalStart: number | undefined;

	constructor(port: AsyncSerialPort) {
		this.#port = port;
	}

	/** Runs the command of an output line, if it has one. Returns a description of the problem if it failed. */
	async run(line: string) {
		const receivedAt = performance.now();
		if (!line.startsWith(PREFIX))
			return undefined;
		const [name, ...args] = line.slice(PREFIX.length).split(" ");
		const numbers = args.map(Number);
		if (numbers.some(Number.isNaN))
			throw new Error(`invalid arguments: ${line}`);
		switch (name) {
			case "UART_EXCHANGE": {
				const [baudRate, size, seed] = numbers;
				if (baudRate === undefined || size === undefined || seed === undefined)
					throw new Error(`UART_EXCHANGE needs a baud rate, a size and a seed: ${line}`);
				return exchange(this.#port, baudRate, generatePayload(size, seed));
			}
			case "INTERVAL_START":
				this.#intervalStart = receivedAt;
				return undefined;
			case "INTERVAL_END": {
				const [expectedMs] = numbers;
				if (expectedMs === undefined || this.#intervalStart === undefined)
					throw new Error(`INTERVAL_END needs INTERVAL_START and the expected milliseconds: ${line}`);
				return checkInterval(receivedAt - this.#intervalStart, expectedMs);
			}
			default:
				throw new Error(`unknown host command: ${line}`);
		}
	}
}

function checkInterval(measuredMs: number, expectedMs: number) {
	if (Math.abs(measuredMs - expectedMs) <= expectedMs * INTERVAL_TOLERANCE)
		return undefined;
	return `the interval took ${measuredMs.toFixed(0)} ms instead of ${expectedMs} ms`;
}

/** Sends the payload at the given rate and expects the same data back. */
async function exchange(port: AsyncSerialPort, baudRate: number, payload: Buffer) {
	const debugBaudRate = port.baudRate;
	await port.update({ baudRate });
	try {
		if (!await connect(port))
			return "the test did not open its port";
		await port.write(payload);
		const received = await port.read(payload.length, TRANSFER_TIMEOUT_MS) ?? Buffer.alloc(0);
		const isAccepted = received.equals(payload);
		await port.write(isAccepted ? ACCEPTED : REJECTED);
		await port.drain();
		return isAccepted ? undefined : describeMismatch(payload, received);
	} finally {
		await port.update({ baudRate: debugBaudRate });
	}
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
