import { once } from "node:events";
import { createConnection, type Socket } from "node:net";
import { setTimeout as delay } from "node:timers/promises";

const VERSION = 0x0111;
const BUS_ID = "1-1";
const DEVICE_ID = 0x00010001;
const OPERATION_HEADER_SIZE = 8;
const IMPORT_REQUEST_SIZE = 40;
const DEVICE_RECORD_SIZE = 312;
const URB_HEADER_SIZE = 48;
const SETUP_SIZE = 8;
const IMPORT_REQUEST = 0x8003;
const URB_SUBMIT = 1;
const URB_SUBMIT_REPLY = 3;
const FLAG_ZERO_PACKET = 0x0040;
const STATUS_STALLED = -32;
const TYPE_STANDARD_IN = 0x80;
const TYPE_STANDARD_OUT = 0x00;
const GET_DESCRIPTOR = 6;
const SET_CONFIGURATION = 9;
const CONFIGURATION = 1;
const DESCRIPTOR_CONFIGURATION = 2;
const DESCRIPTOR_ENDPOINT = 5;
const MAX_DESCRIPTOR = 255;
const CONNECT_TIMEOUT_MS = 10000;
const CONNECT_POLL_MS = 100;
const REPLY_TIMEOUT_MS = 5000;

/** Marks an IN endpoint in its address. */
export const ENDPOINT_IN = 0x80;

/** The endpoint numbers of an interface, without their directions. */
export interface BulkEndpoints {
	input: number;
	output: number;
}

interface Setup {
	type: number;
	request: number;
	value?: number;
	index?: number;
}

export class UsbStallError extends Error {}

/** The phone as a USB/IP client sees it. The transfers run one at a time. */
export class UsbDevice {
	readonly #socket: Socket;
	#sequence = 0;

	private constructor(socket: Socket) {
		this.#socket = socket;
	}

	/** Waits until the host controller of the emulator has enumerated the phone. */
	static async connect(port: number) {
		const deadline = performance.now() + CONNECT_TIMEOUT_MS;
		while (performance.now() < deadline) {
			const device = await UsbDevice.#import(port);
			if (device)
				return device;
			await delay(CONNECT_POLL_MS);
		}
		throw new Error("the phone does not appear on the USB");
	}

	static async #import(port: number) {
		const socket = createConnection({ host: "127.0.0.1", port });
		await once(socket, "connect");
		socket.on("error", () => {});
		socket.setNoDelay(true);
		socket.setTimeout(REPLY_TIMEOUT_MS, () => socket.destroy(new Error("the phone does not answer over USB")));
		const request = Buffer.alloc(IMPORT_REQUEST_SIZE);
		request.writeUInt16BE(VERSION, 0);
		request.writeUInt16BE(IMPORT_REQUEST, 2);
		request.write(BUS_ID, OPERATION_HEADER_SIZE);
		socket.write(request);
		try {
			const reply = await readExactly(socket, OPERATION_HEADER_SIZE);
			if (reply.readUInt32BE(4) == 0) {
				await readExactly(socket, DEVICE_RECORD_SIZE);
				return new UsbDevice(socket);
			}
		} catch (error) {
			socket.destroy();
			throw error;
		}
		socket.destroy();
		return undefined;
	}

	/** Selects the configuration of the phone and returns its first endpoint in each direction. */
	async configure(): Promise<BulkEndpoints> {
		const setup = { type: TYPE_STANDARD_IN, request: GET_DESCRIPTOR, value: DESCRIPTOR_CONFIGURATION << 8 };
		const descriptors = await this.controlIn(setup, MAX_DESCRIPTOR);
		const addresses: number[] = [];
		for (let i = 0; i < descriptors.length; i += descriptors[i]!) {
			if (descriptors[i] == 0)
				throw new Error("the configuration has an empty descriptor");
			if (descriptors[i + 1] == DESCRIPTOR_ENDPOINT)
				addresses.push(descriptors[i + 2]!);
		}
		const input = addresses.find(address => address & ENDPOINT_IN);
		const output = addresses.find(address => !(address & ENDPOINT_IN));
		if (!input || !output)
			throw new Error(`the phone needs an endpoint in each direction, it has ${addresses.join(", ")}`);
		await this.controlOut({ type: TYPE_STANDARD_OUT, request: SET_CONFIGURATION, value: CONFIGURATION });
		return { input: input & ~ENDPOINT_IN, output };
	}

	async controlIn(setup: Setup, length: number) {
		return this.#submit({ endpoint: 0, isIn: true, length, setup: encodeSetup(setup, length) });
	}

	async controlOut(setup: Setup, data = Buffer.alloc(0)) {
		await this.#submit({ endpoint: 0, isIn: false, length: data.length, setup: encodeSetup(setup, data.length), data });
	}

	/** Ends the data with a short packet, which is empty after a full one. */
	async write(endpoint: number, data: Buffer) {
		await this.#submit({ endpoint, isIn: false, length: data.length, data, flags: FLAG_ZERO_PACKET });
	}

	/** Reads until a short packet or up to the length. */
	async read(endpoint: number, length: number) {
		return this.#submit({ endpoint, isIn: true, length });
	}

	close() {
		this.#socket.destroy();
	}

	async #submit({ endpoint, isIn, length, setup, data, flags = 0 }: {
		endpoint: number;
		isIn: boolean;
		length: number;
		setup?: Buffer;
		data?: Buffer;
		flags?: number;
	}) {
		const header = Buffer.alloc(URB_HEADER_SIZE);
		const sequence = ++this.#sequence;
		[URB_SUBMIT, sequence, DEVICE_ID, Number(isIn), endpoint, flags, length]
			.forEach((value, i) => header.writeUInt32BE(value, i * 4));
		setup?.copy(header, URB_HEADER_SIZE - SETUP_SIZE);
		this.#socket.write(data ? Buffer.concat([header, data]) : header);

		const reply = await readExactly(this.#socket, URB_HEADER_SIZE);
		if (reply.readUInt32BE(0) != URB_SUBMIT_REPLY || reply.readUInt32BE(4) != sequence)
			throw new Error("the USB/IP server sent an unexpected reply");
		const status = reply.readInt32BE(20);
		const actualLength = reply.readUInt32BE(24);
		const received = isIn && actualLength ? await readExactly(this.#socket, actualLength) : Buffer.alloc(0);
		if (status == STATUS_STALLED)
			throw new UsbStallError(`endpoint ${endpoint} is stalled`);
		if (status != 0)
			throw new Error(`the transfer on endpoint ${endpoint} failed with ${status}`);
		return received;
	}
}

function encodeSetup({ type, request, value = 0, index = 0 }: Setup, length: number) {
	const setup = Buffer.alloc(SETUP_SIZE);
	setup.writeUInt8(type, 0);
	setup.writeUInt8(request, 1);
	setup.writeUInt16LE(value, 2);
	setup.writeUInt16LE(index, 4);
	setup.writeUInt16LE(length, 6);
	return setup;
}

/** Takes the data as it comes: a stream reports unread data again at once, so waiting for the rest would spin. */
async function readExactly(socket: Socket, length: number) {
	const parts: Buffer[] = [];
	let missing = length;
	while (missing > 0) {
		const available = Math.min(missing, socket.readableLength);
		if (available > 0) {
			parts.push(socket.read(available) as Buffer);
			missing -= available;
		} else if (socket.destroyed || socket.readableEnded) {
			throw socket.errored ?? new Error("the USB connection is lost");
		} else {
			await waitForChange(socket);
		}
	}
	return Buffer.concat(parts);
}

async function waitForChange(socket: Socket) {
	await new Promise<void>(resolve => {
		const finish = () => {
			socket.off("readable", finish);
			socket.off("close", finish);
			resolve();
		};
		socket.on("readable", finish);
		socket.on("close", finish);
	});
}
