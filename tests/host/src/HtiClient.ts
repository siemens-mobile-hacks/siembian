import { setTimeout as delay } from "node:timers/promises";

import type { AsyncSerialPort } from "@sie-js/serial";

const SYSTEM_SERVICE = 0x1020DEB6;
const SYSTEM_AUTHENTICATE = 0x01;
const SYSTEM_STOP = 0x04;
const SYSTEM_REBOOT = 0x05;
const SYSTEM_ERROR = 0xFF;
const ERROR_DESCRIPTION_OFFSET = 10;
const HEADER_BYTES = 14;
const CRC_OFFSET = 12;
const VERSION = 1;
const PRIORITY_DATA = 0;
const PRIORITY_CONTROL = 2;
const CRC_POLYNOMIAL = 0x1021;
/* In the time of the host, on which a phone can run several times slower. */
const REPLY_TIMEOUT_MS = 60000;
const CONNECT_TIMEOUT_MS = 1000;
const CONNECT_INTERVAL_MS = 200;

interface Message {
	service: number;
	body: Buffer;
}

/** The host side of HTI, the Harmonized Test Interface of S60. The requests run one at a time. */
export class HtiClient {
	readonly #port: AsyncSerialPort;
	#received = Buffer.alloc(0);

	constructor(port: AsyncSerialPort) {
		this.#port = port;
	}

	/** Authenticates until HTI, which starts late in the boot, answers. */
	async connect(timeoutMs: number) {
		this.#received = Buffer.alloc(0);
		const deadline = performance.now() + timeoutMs;
		while (performance.now() < deadline) {
			await this.#send(SYSTEM_SERVICE, Buffer.from([SYSTEM_AUTHENTICATE]), PRIORITY_CONTROL);
			const reply = await this.#receiveMessage(CONNECT_TIMEOUT_MS);
			if (reply && isAuthentication(reply))
				return;
			await delay(CONNECT_INTERVAL_MS);
		}
		throw new Error("HTI does not answer");
	}

	/** Ends HTI on the phone until the next start. It closes the serial port and does not answer. */
	async stopServer() {
		await this.#send(SYSTEM_SERVICE, Buffer.from([SYSTEM_STOP]), PRIORITY_CONTROL);
	}

	/** Restarts the phone. HTI does not answer. */
	async reboot() {
		await this.#send(SYSTEM_SERVICE, Buffer.from([SYSTEM_REBOOT]), PRIORITY_CONTROL);
	}

	/** Sends a command to a service and returns the body of its answer. */
	async request(service: number, command: Buffer) {
		await this.#send(service, command, PRIORITY_CONTROL);
		return await this.receive(service);
	}

	/** Sends a part of a file. The service answers only after the last part. */
	async sendData(service: number, data: Buffer) {
		await this.#send(service, data, PRIORITY_DATA);
	}

	/** A slow phone answers late, so replies to the repeated authentications can come before the awaited message. */
	async receive(service: number) {
		let reply = await this.#receiveMessage(REPLY_TIMEOUT_MS);
		while (reply && isAuthentication(reply))
			reply = await this.#receiveMessage(REPLY_TIMEOUT_MS);
		if (!reply)
			throw new Error(`the HTI service 0x${service.toString(16)} did not answer`);
		if (reply.service == SYSTEM_SERVICE && reply.body[0] == SYSTEM_ERROR)
			throw new Error(describeError(reply.body));
		if (reply.service != service)
			throw new Error(`the HTI service 0x${reply.service.toString(16)} answered for 0x${service.toString(16)}`);
		return reply.body;
	}

	async #send(service: number, body: Buffer, priority: number) {
		const header = Buffer.alloc(HEADER_BYTES);
		header.writeUInt32LE(service, 0);
		header.writeUInt32LE(body.length, 4);
		header.writeUInt8(VERSION, 8);
		header.writeUInt8(priority, 9);
		header.writeUInt16LE(calculateCrc(header.subarray(0, CRC_OFFSET)), CRC_OFFSET);
		await this.#port.write(Buffer.concat([header, body]));
	}

	async #receiveMessage(timeoutMs: number) {
		const signal = AbortSignal.timeout(timeoutMs);
		for (;;) {
			const message = this.#takeMessage();
			if (message)
				return message;
			const chunk = await this.#port.readNextChunk(signal);
			if (!chunk)
				return undefined;
			this.#received = Buffer.concat([this.#received, chunk]);
		}
	}

	/** The kernel prints to the same line before HTI opens it, so a message starts at the first valid header. */
	#takeMessage(): Message | undefined {
		while (this.#received.length >= HEADER_BYTES) {
			if (calculateCrc(this.#received.subarray(0, CRC_OFFSET)) == this.#received.readUInt16LE(CRC_OFFSET)) {
				const bodyOffset = HEADER_BYTES + this.#received.readUInt8(11);
				const end = bodyOffset + this.#received.readUInt32LE(4);
				if (this.#received.length < end)
					return undefined;
				const message = {
					service: this.#received.readUInt32LE(0),
					body: this.#received.subarray(bodyOffset, end),
				};
				this.#received = this.#received.subarray(end);
				return message;
			}
			this.#received = this.#received.subarray(1);
		}
		return undefined;
	}
}

function isAuthentication({ service, body }: Message) {
	return service == SYSTEM_SERVICE && body[0] == SYSTEM_AUTHENTICATE;
}

function describeError(body: Buffer) {
	const service = body.readUInt32LE(6).toString(16);
	const description = body.toString("utf8", ERROR_DESCRIPTION_OFFSET);
	return `HTI error ${body.readUInt8(1)} of the service 0x${service}: ${body.readInt32LE(2)} ${description}`.trimEnd();
}

/** Mem::Crc of Symbian: CRC-16-CCITT that starts with 0xFFFF. */
function calculateCrc(data: Buffer) {
	let crc = 0xFFFF;
	for (const byte of data) {
		crc ^= byte << 8;
		for (let bit = 0; bit < 8; bit++)
			crc = ((crc << 1) ^ (crc & 0x8000 ? CRC_POLYNOMIAL : 0)) & 0xFFFF;
	}
	return crc;
}
